/*
 * EEZ BB3+ Demo Scope module
 *
 * MIT License
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

/*
    The simulated hardware of the Demo Scope, and the module as a shared library
    for the BB3+ simulator. Everything that a real board does differently is in
    this file. It has five parts:

      - the signals at the inputs: a signal generator for each input, the
        probe, and what the front end does to them (bandwidth, coupling,
        offset, noise)
      - the ADC: a sample is the signal at the time of the sample, plus noise,
        quantized to the bits of the ADC and clipped to its range
      - the FPGA: the decimation modes, the record in the memory, the trigger
        engine with its hysteresis and holdoff, roll mode (the hw_... functions
        of hw.h)
      - the SIMUlator commands, which only the simulator has
      - the bb3_module_library_t, which replaces the SPI link and main()

    A sample is computed when it is read, from the time it was taken (the ADC
    sample index): the record doesn't need the memory of a real scope, and the
    trigger search and the record see the same samples. The noise of a sample
    is a hash of its index, so a sample read twice is the same.
*/

#include <math.h>
#include <string.h>

#include "../module.h"
#include "../hw.h"

// the helpers for the simulator libraries: the time, the module instance, the
// frame exchange
#include <bb3-module-sim.h>

#define PI 3.14159265358979323846
#define RATE SCOPE_MAX_SAMPLE_RATE

// The noise of the front end, in volts at the input connector: a part from the
// amplifier and a part that grows with the volts per division (the
// attenuator, the ADC)
#define AFE_NOISE 0.15e-3
#define AFE_NOISE_PER_DIVISION 0.004

// The high pass of the AC coupling capacitor, and the filters of the trigger
// couplings LF reject (a high pass) and HF reject (a low pass)
#define AC_COUPLING_CUTOFF 10.0
#define TRIGGER_FILTER_CUTOFF 75e3

// A noise sample is the sum of four uniform numbers: close to a normal
// distribution with a sigma of 1, and never beyond this
#define NOISE_BOUND 3.4641016151377544

// A sample of a decimated record is computed from the ADC samples of its
// interval up to this decimation, from the min, the max and the mean of the
// signal over the interval and the statistics of the noise above it
#define EXACT_DECIMATION_MAX 64

// The trigger search: blocks of ADC samples are skipped when the signal and
// its noise can't make the trigger fire in them; the others are split until
// the samples are checked one by one
#define SEARCH_BLOCK 4096
#define SEARCH_SPLIT 64
#define SEARCH_SAMPLES 16
// the work in one update, in samples
#define SEARCH_BUDGET 400000
// further behind than this, the search goes on from there: the trigger
// misses what was before (the dead time of a slow FPGA)
#define SEARCH_MAX_LAG 0.05

////////////////////////////////////////////////////////////////////////////////
// The signal generators of the inputs (SIMUlator:INPut<n>:...)

// in the order of the SCPI enum InputFunction
typedef enum {
    FUNCTION_SINE,
    FUNCTION_SQUARE,
    FUNCTION_TRIANGLE,
    FUNCTION_RAMP,
    FUNCTION_PULSE,
    FUNCTION_DC,
    FUNCTION_NOISE,
    // the probe compensation output of a scope: 1 kHz, 0 to 3 V
    FUNCTION_PROBE_COMPENSATION,
} function_t;

typedef struct {
    function_t function;
    double frequency;
    double amplitude; // volts peak to peak (NOISE: the peak to peak of the noise)
    double offset;
    double duty;      // percent, PULSE
    double phase;     // degrees
    double noise;     // volts RMS of noise on the signal
    double edge;      // seconds from 10 % to 90 % of an edge (SQUARE, PULSE, RAMP)
    double probe;     // the attenuation of the probe on the input: 1, 10 or 100
} input_t;

static input_t inputs[NUM_CHANNELS];

static void reset_inputs(void) {
    static const input_t defaults[NUM_CHANNELS] = {
        { FUNCTION_SINE, 1e3, 3.0, 0.0, 50, 0, 2e-3, 5e-9, 10 },
        { FUNCTION_SQUARE, 1e3, 2.0, 1.0, 50, 0, 2e-3, 10e-9, 10 },
    };
    for (int i = 0; i < NUM_CHANNELS; i++) {
        inputs[i] = defaults[i];
    }
}

////////////////////////////////////////////////////////////////////////////////
// A path: the signal of an input as the ADC (or the trigger comparator) sees
// it, in units of samples (hw.h): dc + ac * shape(phase), plus noise. The
// shape is a sine or straight lines between points, -1 to 1 over a period.

typedef enum {
    SHAPE_FLAT,
    SHAPE_SINE,
    SHAPE_LINES,
} shape_t;

#define MAX_SHAPE_POINTS 6

typedef struct {
    shape_t shape;
    double frequency;
    double phase; // periods at time 0
    double ac;
    double dc;
    int num_points;
    double x[MAX_SHAPE_POINTS]; // 0 .. 1
    double y[MAX_SHAPE_POINTS];
    // the integral of the shape over a period
    double period_integral;
    double sigma;
    // the noise of a channel is the same in each of its paths
    uint32_t noise_seed;
} path_t;

static double shape_value(const path_t *p, double phase) {
    switch (p->shape) {
    case SHAPE_SINE:
        return sin(2 * PI * phase);
    case SHAPE_LINES:
        for (int i = 1; i < p->num_points; i++) {
            if (phase < p->x[i]) {
                double width = p->x[i] - p->x[i - 1];
                if (width <= 0) {
                    return p->y[i];
                }
                return p->y[i - 1] + (p->y[i] - p->y[i - 1]) * (phase - p->x[i - 1]) / width;
            }
        }
        return p->y[p->num_points - 1];
    default:
        return 0;
    }
}

// The integral of the shape from the start of a period to phase (0 .. 1)
static double shape_integral(const path_t *p, double phase) {
    switch (p->shape) {
    case SHAPE_SINE:
        return (1 - cos(2 * PI * phase)) / (2 * PI);
    case SHAPE_LINES: {
        // the trapezoids of the lines up to phase
        double sum = 0;
        for (int i = 1; i < p->num_points; i++) {
            double x0 = p->x[i - 1];
            double x1 = p->x[i];
            if (phase <= x0) {
                break;
            }
            if (phase < x1) {
                double y = p->y[i - 1] + (p->y[i] - p->y[i - 1]) * (phase - x0) / (x1 - x0);
                sum += (p->y[i - 1] + y) / 2 * (phase - x0);
                break;
            }
            sum += (p->y[i - 1] + p->y[i]) / 2 * (x1 - x0);
        }
        return sum;
    }
    default:
        return 0;
    }
}

static double path_value(const path_t *p, double t) {
    if (p->shape == SHAPE_FLAT) {
        return p->dc;
    }
    double u = t * p->frequency + p->phase;
    return p->dc + p->ac * shape_value(p, u - floor(u));
}

// The min and the max of the path (without noise) from t0 to t1
static void path_min_max(const path_t *p, double t0, double t1, double *min, double *max) {
    if (p->shape == SHAPE_FLAT || p->ac == 0) {
        *min = *max = p->dc;
        return;
    }
    if ((t1 - t0) * p->frequency >= 1) {
        *min = p->dc - p->ac;
        *max = p->dc + p->ac;
        return;
    }
    double u0 = t0 * p->frequency + p->phase;
    double period = floor(u0);
    double phase0 = u0 - period;
    double phase1 = t1 * p->frequency + p->phase - period; // below 2
    double a = shape_value(p, phase0);
    double b = shape_value(p, phase1 >= 1 ? phase1 - 1 : phase1);
    double low = a < b ? a : b;
    double high = a < b ? b : a;
    if (p->shape == SHAPE_SINE) {
        static const double peaks[4] = { 0.25, 0.75, 1.25, 1.75 };
        for (int i = 0; i < 4; i++) {
            if (peaks[i] > phase0 && peaks[i] < phase1) {
                if (i % 2 == 0) {
                    high = 1;
                } else {
                    low = -1;
                }
            }
        }
    } else {
        for (int i = 0; i < p->num_points; i++) {
            for (int k = 0; k < 2; k++) {
                double x = p->x[i] + k;
                if (x > phase0 && x < phase1) {
                    if (p->y[i] < low) {
                        low = p->y[i];
                    }
                    if (p->y[i] > high) {
                        high = p->y[i];
                    }
                }
            }
        }
    }
    *min = p->dc + p->ac * low;
    *max = p->dc + p->ac * high;
}

// The mean of the path (without noise) from t0 to t1
static double path_mean(const path_t *p, double t0, double t1) {
    if (p->shape == SHAPE_FLAT || t1 <= t0) {
        return path_value(p, t0);
    }
    double u0 = t0 * p->frequency + p->phase;
    double u1 = t1 * p->frequency + p->phase;
    double periods = floor(u1) - floor(u0);
    double integral = periods * p->period_integral + shape_integral(p, u1 - floor(u1)) - shape_integral(p, u0 - floor(u0));
    return p->dc + p->ac * integral / (u1 - u0);
}

// The gain of a low pass (second order) and of a high pass (first order)
static double low_pass_gain(double frequency, double cutoff) {
    double r = frequency / cutoff;
    return 1 / sqrt(1 + r * r * r * r);
}

static double high_pass_gain(double frequency, double cutoff) {
    double r = frequency / cutoff;
    return r / sqrt(1 + r * r);
}

static void add_point(path_t *p, double x, double y) {
    p->x[p->num_points] = x;
    p->y[p->num_points] = y;
    p->num_points++;
}

// The path of an input through a front end:
//   low_pass   the bandwidth of the path
//   high_pass  the cutoff of a high pass (AC coupling, LF reject), 0 if none
//   ground     the input is disconnected (GND coupling)
static void build_path(path_t *p, uint8_t channel, const hw_afe_t *afe, double low_pass, double high_pass, bool ground) {
    const input_t *input = &inputs[channel];
    memset(p, 0, sizeof(*p));
    p->noise_seed = channel;

    function_t function = input->function;
    double frequency = input->frequency;
    double amplitude = input->amplitude / 2;
    double offset = input->offset;
    double duty = input->duty / 100;
    double edge = input->edge;
    double noise = input->noise;
    if (function == FUNCTION_PROBE_COMPENSATION) {
        function = FUNCTION_SQUARE;
        frequency = 1e3;
        amplitude = 1.5;
        offset = 1.5;
        edge = 2e-6;
    } else if (function == FUNCTION_NOISE) {
        // the peak to peak of a noise is about 6 sigma
        noise = sqrt(noise * noise + input->amplitude * input->amplitude / 36);
    }

    // an edge is a straight line, its 10 % to 90 % is the edge of the signal
    // and the rise time of the bandwidth together
    double rise = 0.35 / low_pass;
    double ramp = sqrt(edge * edge + rise * rise) / 0.8;

    double ac = 0;
    double dc = offset;
    if (ground) {
        dc = 0;
        noise = 0;
    } else {
        p->frequency = frequency;
        p->phase = input->phase / 360;
        switch (function) {
        case FUNCTION_SINE:
            p->shape = SHAPE_SINE;
            break;
        case FUNCTION_SQUARE:
        case FUNCTION_PULSE: {
            double d = function == FUNCTION_SQUARE ? 0.5 : duty < 0.01 ? 0.01 : duty > 0.99 ? 0.99 : duty;
            double e = ramp * frequency;
            double limit = d < 1 - d ? d : 1 - d;
            if (e > limit) {
                e = limit;
            }
            p->shape = SHAPE_LINES;
            add_point(p, 0, -1);
            add_point(p, e, 1);
            add_point(p, d, 1);
            add_point(p, d + e, -1);
            add_point(p, 1, -1);
            break;
        }
        case FUNCTION_TRIANGLE:
            p->shape = SHAPE_LINES;
            add_point(p, 0, -1);
            add_point(p, 0.5, 1);
            add_point(p, 1, -1);
            break;
        case FUNCTION_RAMP: {
            double e = ramp * frequency;
            if (e > 0.5) {
                e = 0.5;
            }
            p->shape = SHAPE_LINES;
            add_point(p, 0, -1);
            add_point(p, 1 - e, 1);
            add_point(p, 1, -1);
            break;
        }
        default:
            p->shape = SHAPE_FLAT;
            break;
        }

        if (p->shape != SHAPE_FLAT) {
            ac = amplitude * low_pass_gain(frequency, low_pass);
            p->period_integral = shape_integral(p, 1);
            if (high_pass > 0) {
                // the capacitor passes no DC: the average of the signal is 0
                ac *= high_pass_gain(frequency, high_pass);
                dc = -ac * p->period_integral;
            }
        } else if (high_pass > 0) {
            dc = 0;
        }
    }

    // units at the ADC: the probe divides, the front end adds its offset
    double units_per_volt = HW_UNITS_PER_DIVISION / afe->volts_per_division;
    p->ac = ac / input->probe * units_per_volt;
    p->dc = (dc / input->probe + afe->offset) * units_per_volt;

    // the noise of the signal and of the front end, less in a narrower path
    double afe_noise = AFE_NOISE + AFE_NOISE_PER_DIVISION * afe->volts_per_division;
    double signal_noise = noise / input->probe;
    p->sigma = sqrt(signal_noise * signal_noise + afe_noise * afe_noise) * sqrt(low_pass / SCOPE_BANDWIDTH) * units_per_volt;
}

////////////////////////////////////////////////////////////////////////////////
// The ADC

static uint64_t hash64(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

// The noise of a sample: about normal, sigma 1, within NOISE_BOUND
static double noise_at(uint32_t seed, int64_t n) {
    uint64_t h = hash64((uint64_t)n ^ ((uint64_t)seed << 58));
    double sum = (double)(h & 0xFFFF) + (double)((h >> 16) & 0xFFFF) + (double)((h >> 32) & 0xFFFF) + (double)(h >> 48);
    return (sum / 65535.0 - 2.0) * 1.7320508075688772;
}

#define CODE_UNITS (1 << HW_SAMPLE_SHIFT)
#define CODE_MAX ((1 << (SCOPE_ADC_BITS - 1)) - 1)
#define CODE_MIN (-(1 << (SCOPE_ADC_BITS - 1)))

static int32_t quantize(double units) {
    double code = floor(units / CODE_UNITS + 0.5);
    if (code > CODE_MAX) {
        code = CODE_MAX;
    } else if (code < CODE_MIN) {
        code = CODE_MIN;
    }
    return (int32_t)code * CODE_UNITS;
}

static int32_t clip(double units) {
    double value = floor(units + 0.5);
    if (value > HW_SAMPLE_MAX) {
        value = HW_SAMPLE_MAX;
    } else if (value < HW_SAMPLE_MIN) {
        value = HW_SAMPLE_MIN;
    }
    return (int32_t)value;
}

// The ADC sample n of a path
static int32_t adc_sample(const path_t *p, int64_t n) {
    return quantize(path_value(p, n / RATE) + p->sigma * noise_at(p->noise_seed, n));
}

// The min and the max of the ADC samples n0 .. n0 + decimation - 1
static void peak_sample(const path_t *p, int64_t n0, uint32_t decimation, int16_t *min, int16_t *max) {
    if (decimation <= EXACT_DECIMATION_MAX) {
        int32_t low = INT32_MAX;
        int32_t high = INT32_MIN;
        for (uint32_t i = 0; i < decimation; i++) {
            int32_t sample = adc_sample(p, n0 + i);
            if (sample < low) {
                low = sample;
            }
            if (sample > high) {
                high = sample;
            }
        }
        *min = (int16_t)low;
        *max = (int16_t)high;
        return;
    }

    double low, high;
    path_min_max(p, n0 / RATE, (n0 + decimation - 1) / RATE, &low, &high);
    // the extremes of the noise of many samples: about sigma * sqrt(2 ln n),
    // a little different in each interval
    double spread = sqrt(2 * log((double)decimation));
    double a = spread * (1 + 0.08 * noise_at(p->noise_seed + 101, n0));
    double b = spread * (1 + 0.08 * noise_at(p->noise_seed + 202, n0));
    a = a < NOISE_BOUND ? a : NOISE_BOUND;
    b = b < NOISE_BOUND ? b : NOISE_BOUND;
    *min = (int16_t)quantize(low - p->sigma * a);
    *max = (int16_t)quantize(high + p->sigma * b);
}

// The mean of the ADC samples n0 .. n0 + decimation - 1, with the fraction
static int16_t high_res_sample(const path_t *p, int64_t n0, uint32_t decimation) {
    if (decimation <= EXACT_DECIMATION_MAX) {
        double sum = 0;
        for (uint32_t i = 0; i < decimation; i++) {
            sum += adc_sample(p, n0 + i);
        }
        return (int16_t)clip(sum / decimation);
    }

    double mean = path_mean(p, n0 / RATE, (n0 + decimation) / RATE);
    double value = mean + p->sigma / sqrt((double)decimation) * noise_at(p->noise_seed + 303, n0);
    // without noise to dither them, the codes average to a code
    if (p->sigma < 0.3 * CODE_UNITS) {
        return (int16_t)quantize(value);
    }
    return (int16_t)clip(value);
}

static int16_t record_sample(const path_t *p, hw_acquire_mode_t mode, int64_t n0, uint32_t decimation) {
    if (mode == HW_ACQUIRE_HIGH_RES) {
        return high_res_sample(p, n0, decimation);
    }
    return (int16_t)adc_sample(p, n0);
}

////////////////////////////////////////////////////////////////////////////////
// The front end

static struct {
    uint64_t start_us;

    hw_afe_t afe[NUM_CHANNELS];
    path_t paths[NUM_CHANNELS];

    // the last sync pulse, as an ADC sample index
    int64_t pulse_index;
    bool pulse_seen;
} sim;

static int64_t now_index(void) {
    return (int64_t)((double)(bb3_sim_time_us() - sim.start_us) * (RATE / 1e6));
}

static double get_low_pass(uint8_t channel) {
    return sim.afe[channel].bandwidth_limit ? SCOPE_BW_LIMIT : SCOPE_BANDWIDTH;
}

static void update_path(uint8_t channel) {
    const hw_afe_t *afe = &sim.afe[channel];
    build_path(&sim.paths[channel], channel, afe, get_low_pass(channel),
        afe->coupling == HW_COUPLING_AC ? AC_COUPLING_CUTOFF : 0, afe->coupling == HW_COUPLING_GND);
}

void hw_afe_set(uint8_t channel, const hw_afe_t *afe) {
    sim.afe[channel] = *afe;
    update_path(channel);
}

// What the trigger comparator sees of a channel: its path, through the filter
// of the trigger coupling
static void build_trigger_path(path_t *p, uint8_t channel, hw_trigger_coupling_t coupling) {
    const hw_afe_t *afe = &sim.afe[channel];
    double low_pass = get_low_pass(channel);
    double high_pass = afe->coupling == HW_COUPLING_AC ? AC_COUPLING_CUTOFF : 0;
    switch (coupling) {
    case HW_TRIGGER_COUPLING_AC:
        if (high_pass < AC_COUPLING_CUTOFF) {
            high_pass = AC_COUPLING_CUTOFF;
        }
        break;
    case HW_TRIGGER_COUPLING_LF_REJECT:
        high_pass = TRIGGER_FILTER_CUTOFF;
        break;
    case HW_TRIGGER_COUPLING_HF_REJECT:
        if (low_pass > TRIGGER_FILTER_CUTOFF) {
            low_pass = TRIGGER_FILTER_CUTOFF;
        }
        break;
    default:
        // the samples of the ADC
        *p = sim.paths[channel];
        return;
    }
    build_path(p, channel, afe, low_pass, high_pass, afe->coupling == HW_COUPLING_GND);
}

////////////////////////////////////////////////////////////////////////////////
// The FPGA: acquisitions

typedef struct {
    hw_state_t state;
    hw_acquisition_t acquisition;
    // the paths when the acquisition started
    path_t paths[NUM_CHANNELS];
    path_t trigger_path;

    // ADC sample indexes: the first sample of stored sample 0 (the samples
    // are stored from the start, in a ring), from where the trigger can fire
    // (the samples before the trigger point are in), where the record is
    // complete
    int64_t start;
    int64_t ready;
    int64_t end;
    // the stored sample that is the first sample of the record
    int64_t first;

    bool forced;
    int64_t trigger;
    int32_t before;
    int32_t after;

    // a trigger that came before ready: it fires at ready
    bool pending;
    bool pending_forced;
} record_t;

static record_t record;
// the record of the last DONE acquisition, while it is still in the memory
static record_t previous;
static bool previous_valid;

static struct {
    int64_t position;
    bool armed_rising;
    bool armed_falling;
    bool has_last_trigger;
    int64_t last_trigger;
} search;

// The numbers of a record in the memory of one channel, and the memory there
// is for a channel with these channels on (see scope_get_memory_per_channel)
static uint64_t record_numbers(const hw_acquisition_t *acquisition) {
    return (uint64_t)acquisition->length * (acquisition->mode == HW_ACQUIRE_PEAK ? 2 : 1);
}

static uint64_t memory_numbers(uint8_t channels) {
    int count = 0;
    for (; channels; channels >>= 1) {
        count += channels & 1;
    }
    return SCOPE_MEMORY_SAMPLES / (count <= 1 ? 1 : count == 2 ? 2 : 4);
}

static int32_t trigger_sample(int64_t n) {
    return adc_sample(&record.trigger_path, n);
}

static void fire(int64_t n, bool forced) {
    const hw_acquisition_t *acquisition = &record.acquisition;
    record.trigger = n;
    record.forced = forced;
    if (acquisition->trigger_source == HW_TRIGGER_SOURCE_EXT) {
        record.before = record.after = 0;
    } else {
        record.before = trigger_sample(n - 1);
        record.after = trigger_sample(n);
    }
    int64_t trigger_stored = (n - record.start) / acquisition->decimation;
    record.first = trigger_stored - acquisition->pre_trigger;
    record.end = record.start + (record.first + (int64_t)acquisition->length) * acquisition->decimation;
    record.state = HW_STATE_POST_TRIGGER;
    record.pending = false;
    search.has_last_trigger = true;
    search.last_trigger = n;
}

// The trigger condition at one sample: true if it fires
static bool check_sample(int32_t value) {
    const hw_acquisition_t *acquisition = &record.acquisition;
    int32_t level = acquisition->trigger_level;
    int32_t hysteresis = acquisition->trigger_hysteresis;
    hw_slope_t slope = acquisition->trigger_slope;
    if (slope != HW_SLOPE_FALLING) {
        if (search.armed_rising && value >= level) {
            return true;
        }
        if (value <= level - hysteresis) {
            search.armed_rising = true;
        }
    }
    if (slope != HW_SLOPE_RISING) {
        if (search.armed_falling && value <= level) {
            return true;
        }
        if (value >= level + hysteresis) {
            search.armed_falling = true;
        }
    }
    return false;
}

// Whether a block with samples within low .. high can be skipped: it can't
// fire, and what it does to the hysteresis is known (it may arm)
static bool skip_block(double low, double high) {
    const hw_acquisition_t *acquisition = &record.acquisition;
    double level = acquisition->trigger_level;
    double hysteresis = acquisition->trigger_hysteresis;
    hw_slope_t slope = acquisition->trigger_slope;
    bool arm_rising = false;
    bool arm_falling = false;

    if (slope != HW_SLOPE_FALLING) {
        if (search.armed_rising) {
            if (high >= level) {
                return false;
            }
        } else if (high <= level - hysteresis) {
            arm_rising = true;
        } else if (low <= level - hysteresis) {
            return false;
        }
    }
    if (slope != HW_SLOPE_RISING) {
        if (search.armed_falling) {
            if (low <= level) {
                return false;
            }
        } else if (low >= level + hysteresis) {
            arm_falling = true;
        } else if (high >= level + hysteresis) {
            return false;
        }
    }

    if (arm_rising) {
        search.armed_rising = true;
    }
    if (arm_falling) {
        search.armed_falling = true;
    }
    return true;
}

static int64_t search_range(int64_t a, int64_t b, int64_t *budget) {
    const path_t *p = &record.trigger_path;
    if (b - a <= SEARCH_SAMPLES) {
        for (int64_t n = a; n < b; n++) {
            if (check_sample(trigger_sample(n))) {
                return n;
            }
        }
        *budget -= b - a;
        return -1;
    }

    double low, high;
    path_min_max(p, a / RATE, (b - 1) / RATE, &low, &high);
    double margin = p->sigma * NOISE_BOUND + CODE_UNITS;
    *budget -= 4;
    if (skip_block(low - margin, high + margin)) {
        return -1;
    }

    int64_t step = (b - a) / SEARCH_SPLIT;
    if (step < SEARCH_SAMPLES) {
        step = SEARCH_SAMPLES;
    }
    for (int64_t s = a; s < b; s += step) {
        int64_t n = search_range(s, s + step < b ? s + step : b, budget);
        if (n >= 0) {
            return n;
        }
    }
    return -1;
}

// The first sample from the search position up to now where the trigger
// fires, -1 if none (yet)
static int64_t search_trigger(int64_t now) {
    int64_t max_lag = (int64_t)(SEARCH_MAX_LAG * RATE);
    if (now - search.position > max_lag) {
        search.position = now - max_lag;
        search.armed_rising = false;
        search.armed_falling = false;
    }

    int64_t budget = SEARCH_BUDGET;
    while (search.position < now && budget > 0) {
        int64_t end = search.position + SEARCH_BLOCK;
        if (end > now) {
            end = now;
        }
        int64_t n = search_range(search.position, end, &budget);
        if (n >= 0) {
            search.position = n + 1;
            return n;
        }
        search.position = end;
    }
    return -1;
}

static void update_acquisition(void) {
    if (record.state == HW_STATE_IDLE || record.state == HW_STATE_DONE) {
        return;
    }
    int64_t now = now_index();

    if (record.state == HW_STATE_PRE_TRIGGER) {
        if (now < record.ready) {
            return;
        }
        record.state = HW_STATE_WAIT_TRIGGER;
    }

    if (record.state == HW_STATE_WAIT_TRIGGER) {
        if (record.pending) {
            fire(record.ready, record.pending_forced);
        } else if (record.acquisition.trigger_source != HW_TRIGGER_SOURCE_EXT) {
            int64_t n = search_trigger(now);
            if (n >= 0) {
                fire(n, false);
            }
        }
    }

    if (record.state == HW_STATE_POST_TRIGGER && now >= record.end) {
        record.state = HW_STATE_DONE;
    }
}

void hw_acquisition_start(const hw_acquisition_t *acquisition) {
    hw_roll_stop();

    // the last DONE record stays if the new one fits beside it
    if (record.state == HW_STATE_DONE) {
        previous = record;
        previous_valid = true;
    }
    if (previous_valid && (previous.acquisition.channels != acquisition->channels ||
            record_numbers(&previous.acquisition) + record_numbers(acquisition) > memory_numbers(acquisition->channels))) {
        previous_valid = false;
    }

    memset(&record, 0, sizeof(record));
    record.acquisition = *acquisition;
    if (record.acquisition.decimation < 1) {
        record.acquisition.decimation = 1;
    }
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        record.paths[i] = sim.paths[i];
    }
    if (acquisition->trigger_source < NUM_CHANNELS) {
        build_trigger_path(&record.trigger_path, acquisition->trigger_source, acquisition->trigger_coupling);
    }

    int64_t now = now_index();
    record.start = now;
    int64_t pre = acquisition->pre_trigger > 0 ? acquisition->pre_trigger : 0;
    record.ready = now + pre * record.acquisition.decimation;
    record.state = HW_STATE_PRE_TRIGGER;

    // the holdoff from the last trigger
    search.position = record.ready;
    if (search.has_last_trigger) {
        int64_t holdoff_end = search.last_trigger + (int64_t)(acquisition->trigger_holdoff * RATE);
        if (holdoff_end > search.position) {
            search.position = holdoff_end;
        }
    }
    search.armed_rising = false;
    search.armed_falling = false;
}

static void trigger_now(bool forced) {
    update_acquisition();
    if (record.state == HW_STATE_PRE_TRIGGER) {
        record.pending = true;
        record.pending_forced = forced;
    } else if (record.state == HW_STATE_WAIT_TRIGGER) {
        int64_t n = forced || !sim.pulse_seen ? now_index() : sim.pulse_index;
        fire(n > record.ready ? n : record.ready, forced);
        update_acquisition();
    }
}

void hw_acquisition_force_trigger(void) {
    trigger_now(true);
}

void hw_acquisition_trigger_at_pulse(void) {
    trigger_now(false);
}

void hw_acquisition_stop(void) {
    update_acquisition();
    if (record.state == HW_STATE_DONE) {
        return;
    }
    if (previous_valid) {
        record = previous;
        previous_valid = false;
    } else {
        record.state = HW_STATE_IDLE;
    }
}

hw_state_t hw_acquisition_get_state(void) {
    update_acquisition();
    return record.state;
}

void hw_acquisition_get_trigger(hw_trigger_info_t *info) {
    info->forced = record.forced;
    info->adc_index = record.trigger - (record.start + record.first * record.acquisition.decimation);
    info->before = record.before;
    info->after = record.after;
}

uint32_t hw_acquisition_get_written(void) {
    update_acquisition();
    if (record.state == HW_STATE_DONE) {
        return record.acquisition.length;
    }
    if (record.state != HW_STATE_POST_TRIGGER) {
        return 0;
    }
    int64_t written = (now_index() - (record.start + record.first * record.acquisition.decimation)) / record.acquisition.decimation;
    if (written < 0) {
        return 0;
    }
    return written < record.acquisition.length ? (uint32_t)written : record.acquisition.length;
}

void hw_memory_read(uint8_t channel, uint32_t first, uint32_t count, int16_t *samples) {
    const hw_acquisition_t *acquisition = &record.acquisition;
    bool peak = acquisition->mode == HW_ACQUIRE_PEAK;
    if (channel >= NUM_CHANNELS || !(acquisition->channels & (1 << channel))) {
        memset(samples, 0, count * (peak ? 2 : 1) * sizeof(int16_t));
        return;
    }
    const path_t *p = &record.paths[channel];
    uint32_t decimation = acquisition->decimation;
    int64_t n = record.start + (record.first + first) * decimation;
    for (uint32_t i = 0; i < count; i++, n += decimation) {
        if (peak) {
            peak_sample(p, n, decimation, &samples[2 * i], &samples[2 * i + 1]);
        } else {
            samples[i] = record_sample(p, acquisition->mode, n, decimation);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// The FPGA: roll mode

static struct {
    bool active;
    uint8_t channels;
    uint32_t decimation;
    int64_t start;
    uint64_t taken;
} roll;

void hw_roll_start(uint8_t channels, uint32_t decimation) {
    record.state = HW_STATE_IDLE;
    previous_valid = false;
    roll.active = true;
    roll.channels = channels;
    roll.decimation = decimation < 1 ? 1 : decimation;
    roll.start = now_index();
    roll.taken = 0;
}

uint32_t hw_roll_available(void) {
    if (!roll.active) {
        return 0;
    }
    uint64_t intervals = (uint64_t)((now_index() - roll.start) / roll.decimation);
    uint64_t available = intervals - roll.taken;
    return available > 1000000 ? 1000000 : (uint32_t)available;
}

void hw_roll_read(uint8_t channel, uint32_t count, int16_t *pairs) {
    const path_t *p = &sim.paths[channel];
    for (uint32_t i = 0; i < count; i++) {
        int64_t n = roll.start + (int64_t)(roll.taken + i) * roll.decimation;
        peak_sample(p, n, roll.decimation, &pairs[2 * i], &pairs[2 * i + 1]);
    }
}

void hw_roll_consume(uint32_t count) {
    roll.taken += count;
}

void hw_roll_stop(void) {
    roll.active = false;
}

////////////////////////////////////////////////////////////////////////////////
// Time, serial number

uint32_t hw_tick_ms(void) {
    return (uint32_t)((bb3_sim_time_us() - sim.start_us) / 1000U);
}

// from the instance name, so the module in each slot has its own
void hw_get_unique_id(uint32_t id[3]) {
    bb3_sim_get_unique_id(id);
}

////////////////////////////////////////////////////////////////////////////////
// The SIMUlator commands: the signal generators of the inputs

static input_t *get_input(bb3_scpi_req_t *req, int32_t suffix, uint8_t *channel) {
    if (suffix < 1 || suffix > NUM_CHANNELS) {
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_HEADER_SUFFIX_OUT_OF_RANGE);
        return NULL;
    }
    *channel = (uint8_t)(suffix - 1);
    return &inputs[*channel];
}

// A number parameter of an input, into *value (a double)
static bb3_scpi_result_t set_input_number(bb3_scpi_req_t *req, int32_t suffix, bb3_scpi_number_t number, double *(*member)(input_t *), float min, float max, float def) {
    uint8_t channel;
    input_t *input = get_input(req, suffix, &channel);
    if (!input) {
        return BB3_SCPI_RESULT_ERROR;
    }
    double *target = member(input);
    float value = (float)*target;
    if (!bb3_scpi_get_number(req, &number, &value, min, max, def, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    *target = value;
    update_path(channel);
    return BB3_SCPI_RESULT_OK;
}

static bb3_scpi_result_t get_input_number(bb3_scpi_req_t *req, int32_t suffix, double *(*member)(input_t *)) {
    uint8_t channel;
    input_t *input = get_input(req, suffix, &channel);
    if (!input) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_number(req, *member(input));
}

static double *member_frequency(input_t *input) { return &input->frequency; }
static double *member_amplitude(input_t *input) { return &input->amplitude; }
static double *member_offset(input_t *input) { return &input->offset; }
static double *member_duty(input_t *input) { return &input->duty; }
static double *member_phase(input_t *input) { return &input->phase; }
static double *member_noise(input_t *input) { return &input->noise; }
static double *member_edge(input_t *input) { return &input->edge; }

bb3_scpi_result_t scpi_cmd_simulatorInputFunction(bb3_scpi_req_t *req, int32_t suffix1, int32_t function) {
    uint8_t channel;
    input_t *input = get_input(req, suffix1, &channel);
    if (!input) {
        return BB3_SCPI_RESULT_ERROR;
    }
    input->function = (function_t)function;
    update_path(channel);
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_simulatorInputFunctionQ(bb3_scpi_req_t *req, int32_t suffix1) {
    uint8_t channel;
    input_t *input = get_input(req, suffix1, &channel);
    if (!input) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_choice(req, input->function);
}

bb3_scpi_result_t scpi_cmd_simulatorInputFrequency(bb3_scpi_req_t *req, int32_t suffix1, bb3_scpi_number_t frequency) {
    return set_input_number(req, suffix1, frequency, member_frequency, 1e-3f, 1e9f, 1e3f);
}

bb3_scpi_result_t scpi_cmd_simulatorInputFrequencyQ(bb3_scpi_req_t *req, int32_t suffix1) {
    return get_input_number(req, suffix1, member_frequency);
}

bb3_scpi_result_t scpi_cmd_simulatorInputAmplitude(bb3_scpi_req_t *req, int32_t suffix1, bb3_scpi_number_t amplitude) {
    return set_input_number(req, suffix1, amplitude, member_amplitude, 0, 1000, 1);
}

bb3_scpi_result_t scpi_cmd_simulatorInputAmplitudeQ(bb3_scpi_req_t *req, int32_t suffix1) {
    return get_input_number(req, suffix1, member_amplitude);
}

bb3_scpi_result_t scpi_cmd_simulatorInputOffset(bb3_scpi_req_t *req, int32_t suffix1, bb3_scpi_number_t offset) {
    return set_input_number(req, suffix1, offset, member_offset, -500, 500, 0);
}

bb3_scpi_result_t scpi_cmd_simulatorInputOffsetQ(bb3_scpi_req_t *req, int32_t suffix1) {
    return get_input_number(req, suffix1, member_offset);
}

bb3_scpi_result_t scpi_cmd_simulatorInputDuty(bb3_scpi_req_t *req, int32_t suffix1, bb3_scpi_number_t duty) {
    return set_input_number(req, suffix1, duty, member_duty, 1, 99, 50);
}

bb3_scpi_result_t scpi_cmd_simulatorInputDutyQ(bb3_scpi_req_t *req, int32_t suffix1) {
    return get_input_number(req, suffix1, member_duty);
}

bb3_scpi_result_t scpi_cmd_simulatorInputPhase(bb3_scpi_req_t *req, int32_t suffix1, bb3_scpi_number_t phase) {
    return set_input_number(req, suffix1, phase, member_phase, 0, 360, 0);
}

bb3_scpi_result_t scpi_cmd_simulatorInputPhaseQ(bb3_scpi_req_t *req, int32_t suffix1) {
    return get_input_number(req, suffix1, member_phase);
}

bb3_scpi_result_t scpi_cmd_simulatorInputNoise(bb3_scpi_req_t *req, int32_t suffix1, bb3_scpi_number_t noise) {
    return set_input_number(req, suffix1, noise, member_noise, 0, 100, 0);
}

bb3_scpi_result_t scpi_cmd_simulatorInputNoiseQ(bb3_scpi_req_t *req, int32_t suffix1) {
    return get_input_number(req, suffix1, member_noise);
}

bb3_scpi_result_t scpi_cmd_simulatorInputEdge(bb3_scpi_req_t *req, int32_t suffix1, bb3_scpi_number_t edge) {
    return set_input_number(req, suffix1, edge, member_edge, 1e-10f, 1, 5e-9f);
}

bb3_scpi_result_t scpi_cmd_simulatorInputEdgeQ(bb3_scpi_req_t *req, int32_t suffix1) {
    return get_input_number(req, suffix1, member_edge);
}

bb3_scpi_result_t scpi_cmd_simulatorInputProbe(bb3_scpi_req_t *req, int32_t suffix1, bb3_scpi_number_t ratio) {
    uint8_t channel;
    input_t *input = get_input(req, suffix1, &channel);
    if (!input) {
        return BB3_SCPI_RESULT_ERROR;
    }
    float value = (float)input->probe;
    if (!bb3_scpi_get_number(req, &ratio, &value, 1, 100, 10, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    if (value != 1.0f && value != 10.0f && value != 100.0f) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    }
    input->probe = value;
    update_path(channel);
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_simulatorInputProbeQ(bb3_scpi_req_t *req, int32_t suffix1) {
    uint8_t channel;
    input_t *input = get_input(req, suffix1, &channel);
    if (!input) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_number(req, input->probe);
}

////////////////////////////////////////////////////////////////////////////////
// The module library

// The link with BB3+ (bb3-module.h), and the frame for the next exchange,
// built in the previous one. The scope has no sample streams.
static struct {
    bb3_sim_exchange_t exchange;
    bb3_link_t link;
    uint8_t field_versions[MODULE_NUM_FIELDS];
} sim_link;

// The module in the slot slot_index. The library is one module: for the same
// module in another slot the simulator loads a copy of it.
static bool init(const bb3_sim_board_t *board, int slot_index) {
    bb3_sim_instance_init("demo-scope", board, slot_index);

    memset(&sim, 0, sizeof(sim));
    memset(&record, 0, sizeof(record));
    memset(&search, 0, sizeof(search));
    memset(&roll, 0, sizeof(roll));
    previous_valid = false;
    sim.start_us = bb3_sim_time_us();
    reset_inputs();
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        hw_afe_t afe = { 0.1f, 0.0f, HW_COUPLING_DC, false };
        hw_afe_set(i, &afe);
    }

    memset(&sim_link, 0, sizeof(sim_link));
    bb3_link_init(&sim_link.link, sim_link.field_versions, MODULE_NUM_FIELDS, NULL, 0);

    return module_init();
}

// One exchange of frames. As on the SPI link, the frame that goes out was built
// before the frame that comes in was seen, so a reply comes one exchange later.
static int transmit(const uint8_t *in_data, uint8_t *out_data, int data_length) {
    if (!bb3_sim_receive(&sim_link.exchange, &sim_link.link, in_data, out_data, data_length)) {
        return -1;
    }

    // the main loop of the firmware
    module_tick();

    bb3_sim_build(&sim_link.exchange, &sim_link.link, data_length);
    return 0;
}

// There is no sync line in the simulator, BB3+ calls this instead. It is like an
// interrupt: it can come at any moment, so it only records the pulse.
static void sync_pulse(void) {
    // the FPGA keeps the time of the pulse, for an EXT trigger
    sim.pulse_index = now_index();
    sim.pulse_seen = true;
    // the trigger run (*TRG)
    bb3_sync_on_pulse();
}

// The front: a plain mask with the name of the module and a LED for the
// acquisition
static const bb3_sim_led_t leds[] = {
    { "Yellow: waits for the trigger, green: triggered", 8.9f, 26.5f, 2.9f, 2, { 0xFFD000, 0x20E040 } }
};

static void get_leds(uint8_t *states) {
    hw_state_t state = hw_acquisition_get_state();
    states[0] = state == HW_STATE_IDLE ? 0 : state == HW_STATE_PRE_TRIGGER || state == HW_STATE_WAIT_TRIGGER ? 1 : 2;
}

static const bb3_sim_front_t front = {
    .width = 1,
    .leds = leds,
    .num_leds = 1,
    .get_leds = get_leds
};

static bb3_module_library_t module_library = {
    .module_type = MODULE_INFO_TYPE,
    .name = "Demo Scope",
    .init = init,
    .transmit = transmit,
    .sync_pulse = sync_pulse,
    .front = &front
};

BB3_DLLEXPORT bb3_module_library_t *bb3_get_module_library() {
    return &module_library;
}
