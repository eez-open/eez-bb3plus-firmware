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

#include <math.h>
#include <string.h>

#include "module.h"
#include "hw.h"

////////////////////////////////////////////////////////////////////////////////
// The acquisitions and the traces. The cycle of a running scope:
//
//   arm      the settings give the sample rate, the record length and the
//            trigger position; the FPGA (hw.h) starts recording
//   trigger  the FPGA finds the trigger, or the AUTO sweep forces one when
//            none comes
//   process  the samples of the record that fall on the screen are read, a
//            chunk in each tick, and turned into the points of the traces:
//            the min and the max of the samples of each point when there are
//            many, sin(x)/x interpolation between them when there are few
//   publish  the traces go to BB3+ (bb3_traces_send), then the next arm
//
// A stopped scope keeps its last record: a new timebase, position or scale
// shows it again from the samples (process without an acquisition).

// The intervals between the points of a trace: 60 in a division
#define POINT_INTERVALS (TRACE_POINTS - 1)

// Samples recorded beyond each side of the screen, for the interpolation
#define MARGIN_SAMPLES 8

// The samples on each side of a point the sin(x)/x interpolation takes
#define SINC_TAPS 4

// A record with fewer samples than this on the screen is interpolated
#define SPARSE_MAX_SAMPLES (2 * POINT_INTERVALS + 2 * (SINC_TAPS + 2) + 4)

// The samples read from the memory at once, and in one tick (all the
// channels together): the rest waits for the next tick, so the link with
// BB3+ is not held up
#define CHUNK_SAMPLES 2048
#define SAMPLES_PER_TICK 65536

// A record that takes longer than this to come in is shown while it comes
// in, every PREVIEW_PERIOD_MS
#define PREVIEW_RECORD_TIME 0.2
#define PREVIEW_PERIOD_MS 100

// The status shows the result of the last capture for this long, then what
// the trigger is waiting for
#define STATUS_HOLD_MS 300

// The measurements in roll mode are made this often
#define ROLL_MEASURE_PERIOD_MS 500

// The hysteresis of the trigger, in divisions: the signal has to go this far
// back over the level before the trigger is armed again
#define TRIGGER_HYSTERESIS 0.1f
#define TRIGGER_HYSTERESIS_NOISE_REJECT 0.5f

// What the settings give
typedef struct {
    uint8_t channels;
    hw_acquire_mode_t mode;
    bool roll;
    uint32_t decimation;
    double sample_rate;
    uint32_t length;
    int64_t pre_trigger;
} acquisition_t;

static struct {
    acquisition_t acquisition;
    bool armed;
    // the settings changed: start again
    bool settings_changed;
    uint32_t armed_ms;

    // AUTO: when the trigger started to wait, the last capture was forced
    bool waiting;
    uint32_t wait_start_ms;
    bool last_forced;
    uint32_t last_capture_ms;
    bool have_capture;

    // the captures in a second, for the field capture_rate
    uint32_t rate_start_ms;
    uint32_t rate_count;

    // the BB3+ trigger (EXT): *TRG came, the capture it triggers ends the run
    bool ext_started;

    // the last record that was processed (a capture), for a stopped scope
    // and :WAVeform:DATA?
    scope_record_t record;

    // the points of the traces in volts: the min and the max, NAN where the
    // point has no sample
    bool has_points[NUM_CHANNELS];
    float point_min[NUM_CHANNELS][TRACE_POINTS];
    float point_max[NUM_CHANNELS][TRACE_POINTS];
    // the mean of the samples of a point, for the averaging
    float point_mean[NUM_CHANNELS][TRACE_POINTS];

    // the average of the captures (acquire mode AVERAGE)
    float average[NUM_CHANNELS][TRACE_POINTS];
    uint32_t averaged;

    // roll mode
    uint32_t roll_measure_ms;

    // the traces as BB3+ gets them, in two buffers: the runtime reads the
    // last one sent (and sends it again when BB3+ asks for the assets), the
    // next one is written in the other
    int16_t trace_points[2][PROJECT_CHANNELS][2 * TRACE_POINTS];
    bb3_trace_t traces[2][PROJECT_CHANNELS];
    uint8_t write_buffer;
    bool publish;
    uint32_t capture;
} scope;

// Turning the samples of a record into the points of the traces
static struct {
    bool active;
    // a new capture; false: a stopped scope shows its record again
    bool capture;
    // a capture shown while it comes in
    bool preview;
    uint32_t preview_ms;

    scope_record_t record;
    uint8_t channels;

    // the time of the left edge of the screen from the trigger, and between
    // two points
    double screen_start;
    double point_time;
    double sample_time;

    // few samples: sin(x)/x interpolation
    bool sparse;

    // the samples of the record read: first .. end - 1, next is the next one
    uint32_t first;
    uint32_t end;
    uint32_t next;
    // the samples on the screen, they are measured
    uint32_t measure_first;
    uint32_t measure_end;

    float point_min[NUM_CHANNELS][TRACE_POINTS];
    float point_max[NUM_CHANNELS][TRACE_POINTS];
    float point_sum[NUM_CHANNELS][TRACE_POINTS];
    uint32_t point_count[NUM_CHANNELS][TRACE_POINTS];

    int16_t sparse_samples[NUM_CHANNELS][2 * SPARSE_MAX_SAMPLES];
} job;

////////////////////////////////////////////////////////////////////////////////
// The acquisition the settings give

static uint8_t get_enabled_channels(void) {
    uint8_t channels = 0;
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        if (module_fields.ch[i].enabled) {
            channels |= 1 << i;
        }
    }
    return channels;
}

static int count_channels(uint8_t channels) {
    int count = 0;
    for (; channels; channels >>= 1) {
        count += channels & 1;
    }
    return count;
}

// The memory has a bank for each pair of channels: one channel has all of
// it, two channels a half each, three or four a quarter each. A sample of a
// peak detect acquisition has two numbers.
uint32_t scope_get_memory_per_channel(void) {
    int count = count_channels(get_enabled_channels());
    uint32_t samples = SCOPE_MEMORY_SAMPLES / (count <= 1 ? 1 : count == 2 ? 2 : 4);
    if (module_fields.acquire_mode == MODULE_ENUM_ACQUIRE_MODE_PEAK) {
        samples /= 2;
    }
    return samples;
}

static uint32_t get_memory_depth(uint32_t memory) {
    uint32_t depth;
    switch (module_fields.memory_depth) {
    case MODULE_ENUM_MEMORY_DEPTH_POINTS_1K:
        depth = 1000;
        break;
    case MODULE_ENUM_MEMORY_DEPTH_POINTS_10K:
        depth = 10000;
        break;
    case MODULE_ENUM_MEMORY_DEPTH_POINTS_100K:
        depth = 100000;
        break;
    case MODULE_ENUM_MEMORY_DEPTH_POINTS_1_M:
        depth = 1000000;
        break;
    default:
        // AUTO and MAX
        depth = memory;
        break;
    }
    return depth < memory ? depth : memory;
}

// ceil of a count from the float settings: the timebase in a float is off by
// up to about 1e-7 of its value, 0.5 ms * 50 MSa/s is 250000.012
static double ceil_count(double count) {
    return ceil(count * (1 - 1e-6));
}

static bool is_roll(void) {
    return module_fields.run_state == MODULE_ENUM_RUN_STATE_RUN &&
        module_fields.trigger_sweep == MODULE_ENUM_TRIGGER_SWEEP_AUTO &&
        module_fields.timebase_scale >= ROLL_TIMEBASE * 0.999f;
}

static void get_acquisition(acquisition_t *acquisition) {
    memset(acquisition, 0, sizeof(*acquisition));

    acquisition->channels = get_enabled_channels();
    switch (module_fields.acquire_mode) {
    case MODULE_ENUM_ACQUIRE_MODE_PEAK:
        acquisition->mode = HW_ACQUIRE_PEAK;
        break;
    case MODULE_ENUM_ACQUIRE_MODE_HIGH_RES:
        acquisition->mode = HW_ACQUIRE_HIGH_RES;
        break;
    default:
        // AVERAGE averages whole captures, each is a NORMAL one
        acquisition->mode = HW_ACQUIRE_NORMAL;
        break;
    }

    double screen_time = HORIZONTAL_DIVISIONS * (double)module_fields.timebase_scale;
    double screen_samples = screen_time * SCOPE_MAX_SAMPLE_RATE;

    if (is_roll()) {
        // an interval of the FPGA for each point of the screen
        acquisition->roll = true;
        double decimation = round(screen_samples / POINT_INTERVALS);
        acquisition->decimation = decimation < 1 ? 1 : (uint32_t)decimation;
        acquisition->sample_rate = SCOPE_MAX_SAMPLE_RATE / acquisition->decimation;
        acquisition->length = TRACE_POINTS;
        return;
    }

    // The highest sample rate the depth allows for the screen. AUTO records
    // the screen (and a few samples beyond it), a fixed depth or MAX records
    // that many samples, the screen in the middle of them.
    uint32_t memory = scope_get_memory_per_channel();
    uint32_t depth = get_memory_depth(memory);
    double decimation = ceil_count(screen_samples / depth);
    if (decimation < 1) {
        decimation = 1;
    } else if (decimation > 4e9) {
        decimation = 4e9;
    }
    acquisition->decimation = (uint32_t)decimation;
    acquisition->sample_rate = SCOPE_MAX_SAMPLE_RATE / decimation;

    if (module_fields.memory_depth == MODULE_ENUM_MEMORY_DEPTH_AUTO) {
        double length = ceil_count(screen_time * acquisition->sample_rate) + 2 * MARGIN_SAMPLES;
        acquisition->length = length < memory ? (uint32_t)length : memory;
    } else {
        acquisition->length = depth;
    }

    // the record starts this long before the trigger
    double start = module_fields.timebase_position - acquisition->length / (2 * acquisition->sample_rate);
    double pre_trigger = round(-start * acquisition->sample_rate);
    if (pre_trigger > memory) {
        pre_trigger = memory;
    }
    acquisition->pre_trigger = (int64_t)pre_trigger;
}

double scope_get_sample_rate(void) {
    acquisition_t acquisition;
    get_acquisition(&acquisition);
    return acquisition.sample_rate;
}

uint32_t scope_get_record_length(void) {
    acquisition_t acquisition;
    get_acquisition(&acquisition);
    return acquisition.length;
}

////////////////////////////////////////////////////////////////////////////////
// Volts and samples

// The offset the front end adds, in volts at the probe tip: an inverted
// channel is inverted after the ADC, so the front end moves the signal the
// other way
static float get_afe_offset(uint8_t channel) {
    float offset = module_fields.ch[channel].offset;
    return module_fields.ch[channel].invert ? -offset : offset;
}

static void apply_afe(void) {
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        float probe = settings_probe_ratio(i);
        hw_afe_t afe = {
            .volts_per_division = module_fields.ch[i].scale / probe,
            .offset = get_afe_offset(i) / probe,
            .coupling = module_fields.ch[i].coupling == MODULE_ENUM_CHANNEL_COUPLING_AC ? HW_COUPLING_AC :
                module_fields.ch[i].coupling == MODULE_ENUM_CHANNEL_COUPLING_GND ? HW_COUPLING_GND : HW_COUPLING_DC,
            .bandwidth_limit = module_fields.ch[i].bw_limit,
        };
        hw_afe_set(i, &afe);
    }
}

// The trigger level in units of the source channel
static int32_t get_trigger_level_units(void) {
    uint8_t source = (uint8_t)module_fields.trigger_source;
    if (source >= NUM_CHANNELS) {
        return 0;
    }
    float level = module_fields.trigger_level;
    if (module_fields.ch[source].invert) {
        level = -level;
    }
    float units = (level + get_afe_offset(source)) / module_fields.ch[source].scale * HW_UNITS_PER_DIVISION;
    return (int32_t)lroundf(units);
}

// The slope the FPGA sees: an inverted channel is inverted after the ADC
static hw_slope_t get_trigger_slope(void) {
    uint8_t source = (uint8_t)module_fields.trigger_source;
    hw_slope_t slope = module_fields.trigger_slope == MODULE_ENUM_TRIGGER_SLOPE_FALLING ? HW_SLOPE_FALLING :
        module_fields.trigger_slope == MODULE_ENUM_TRIGGER_SLOPE_EITHER ? HW_SLOPE_EITHER : HW_SLOPE_RISING;
    if (source < NUM_CHANNELS && module_fields.ch[source].invert && slope != HW_SLOPE_EITHER) {
        slope = slope == HW_SLOPE_RISING ? HW_SLOPE_FALLING : HW_SLOPE_RISING;
    }
    return slope;
}

// The volts on the screen of a sample of the record, with the inversion of
// now (a stopped scope inverts its record too)
static inline float sample_to_volts(const scope_record_t *record, uint8_t channel, float sample) {
    float volts = sample * record->volts_per_unit[channel] - record->offset[channel];
    return module_fields.ch[channel].invert ? -volts : volts;
}

////////////////////////////////////////////////////////////////////////////////
// The traces

static int16_t volts_to_trace(uint8_t channel, float volts) {
    float divisions = (volts + module_fields.ch[channel].offset) / module_fields.ch[channel].scale;
    float units = divisions * BB3_TRACE_UNITS_PER_DIVISION;
    if (units > 32000.0f) {
        units = 32000.0f;
    } else if (units < -32000.0f) {
        units = -32000.0f;
    }
    return (int16_t)lroundf(units);
}

// The traces of the points, in the buffer that is not sent: published in a
// tick in which the runtime is not sending another capture
static void build_traces(void) {
    uint8_t buffer = scope.write_buffer;
    for (uint8_t i = 0; i < PROJECT_CHANNELS; i++) {
        bb3_trace_t *trace = &scope.traces[buffer][i];
        int16_t *points = scope.trace_points[buffer][i];
        trace->field_index = MODULE_FIELD_CH(i, MODULE_CH_TRACE);
        trace->points = points;
        if (i >= NUM_CHANNELS || !module_fields.ch[i].enabled || !scope.has_points[i]) {
            trace->num_points = 0;
            continue;
        }
        trace->num_points = TRACE_POINTS;
        for (int j = 0; j < TRACE_POINTS; j++) {
            float min = scope.point_min[i][j];
            float max = scope.point_max[i][j];
            if (isnan(min)) {
                points[2 * j] = BB3_TRACE_EMPTY_MIN;
                points[2 * j + 1] = BB3_TRACE_EMPTY_MAX;
            } else {
                points[2 * j] = volts_to_trace(i, min);
                points[2 * j + 1] = volts_to_trace(i, max);
            }
        }
    }
    scope.publish = true;
}

static void publish(void) {
    if (scope.publish && !bb3_traces_is_sending()) {
        bb3_traces_send(++scope.capture, scope.traces[scope.write_buffer], PROJECT_CHANNELS);
        scope.write_buffer ^= 1;
        scope.publish = false;
    }
}

static void clear_points(void) {
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        scope.has_points[i] = false;
        for (int j = 0; j < TRACE_POINTS; j++) {
            scope.point_min[i][j] = NAN;
            scope.point_max[i][j] = NAN;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Processing a record

// The measurements of a channel start: the samples can have the volts of the
// range of the ADC
static void begin_measurement(uint8_t channel, double time_step, uint32_t count) {
    float scale = module_fields.ch[channel].scale;
    float offset = module_fields.ch[channel].offset;
    measure_begin(channel, time_step, count, -ADC_DIVISIONS * scale - offset, ADC_DIVISIONS * scale - offset);
}

static bool is_averaged(void) {
    return job.capture && module_fields.acquire_mode == MODULE_ENUM_ACQUIRE_MODE_AVERAGE;
}

static void job_start(const scope_record_t *record, bool capture) {
    job.active = true;
    job.capture = capture;
    job.record = *record;
    job.channels = record->channels & get_enabled_channels();

    double screen_time = HORIZONTAL_DIVISIONS * (double)module_fields.timebase_scale;
    job.screen_start = module_fields.timebase_position - screen_time / 2;
    job.point_time = screen_time / POINT_INTERVALS;
    job.sample_time = 1.0 / record->sample_rate;
    job.sparse = job.point_time / job.sample_time < 2.0;

    job.preview = capture && record->length * job.sample_time > PREVIEW_RECORD_TIME;
    job.preview_ms = hw_tick_ms();

    // the samples of the points: of the whole width of the edge points, or
    // the samples the interpolation needs
    double margin = job.sparse ? SINC_TAPS + 1 : 0;
    double half_point = job.sparse ? 0 : job.point_time / 2;
    double first = floor((job.screen_start - half_point - record->time_origin) / job.sample_time) - margin;
    double last = ceil((job.screen_start + screen_time + half_point - record->time_origin) / job.sample_time) + margin;
    if (first < 0) {
        first = 0;
    }
    if (last > (double)record->length - 1) {
        last = (double)record->length - 1;
    }
    job.first = (uint32_t)first;
    job.end = last >= first ? (uint32_t)last + 1 : job.first;
    if (job.sparse && job.end - job.first > SPARSE_MAX_SAMPLES) {
        job.end = job.first + SPARSE_MAX_SAMPLES;
    }
    job.next = job.first;

    double measure_first = ceil((job.screen_start - record->time_origin) / job.sample_time);
    double measure_last = floor((job.screen_start + screen_time - record->time_origin) / job.sample_time);
    if (measure_first < first) {
        measure_first = first;
    }
    if (measure_last > last) {
        measure_last = last;
    }
    job.measure_first = (uint32_t)measure_first;
    job.measure_end = measure_last >= measure_first ? (uint32_t)measure_last + 1 : job.measure_first;

    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        for (int j = 0; j < TRACE_POINTS; j++) {
            job.point_min[i][j] = INFINITY;
            job.point_max[i][j] = -INFINITY;
            job.point_sum[i][j] = 0;
            job.point_count[i][j] = 0;
        }
    }

    // the samples on the screen are measured, the averaged trace in AVERAGE
    // (at the end of the capture)
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        if (!(job.channels & (1 << i))) {
            measure_clear(i);
        } else if (is_averaged()) {
            // measure_add does nothing until then
        } else if (job.sparse) {
            // the points of the screen: the min and the max of each in peak
            // detect
            if (record->peak) {
                begin_measurement(i, job.point_time / 2, 2 * TRACE_POINTS);
            } else {
                begin_measurement(i, job.point_time, TRACE_POINTS);
            }
        } else if (record->peak) {
            begin_measurement(i, job.sample_time / 2, 2 * (job.measure_end - job.measure_first));
        } else {
            begin_measurement(i, job.sample_time, job.measure_end - job.measure_first);
        }
    }
}

static void job_process_chunk(uint8_t channel, uint32_t first, uint32_t count) {
    static int16_t samples[2 * CHUNK_SAMPLES];
    const scope_record_t *record = &job.record;
    bool peak = record->peak;

    if (job.sparse) {
        hw_memory_read(channel, first, count, job.sparse_samples[channel] + (peak ? 2 : 1) * (first - job.first));
        return;
    }

    hw_memory_read(channel, first, count, samples);

    // the point of a sample: the nearest one
    double point = (record->time_origin + first * job.sample_time - job.screen_start) / job.point_time + 0.5;
    double point_step = job.sample_time / job.point_time;

    for (uint32_t i = 0; i < count; i++) {
        float a, b;
        if (peak) {
            a = sample_to_volts(record, channel, samples[2 * i]);
            b = sample_to_volts(record, channel, samples[2 * i + 1]);
            if (a > b) {
                float t = a;
                a = b;
                b = t;
            }
        } else {
            a = b = sample_to_volts(record, channel, samples[i]);
        }

        int j = (int)floor(point + i * point_step);
        if (j >= 0 && j < TRACE_POINTS) {
            if (a < job.point_min[channel][j]) {
                job.point_min[channel][j] = a;
            }
            if (b > job.point_max[channel][j]) {
                job.point_max[channel][j] = b;
            }
            job.point_sum[channel][j] += (a + b) / 2;
            job.point_count[channel][j]++;
        }

        uint32_t index = first + i;
        if (index >= job.measure_first && index < job.measure_end) {
            measure_add(channel, a);
            if (peak) {
                measure_add(channel, b);
            }
        }
    }
}

// Lanczos window of sin(x)/x
static double lanczos(double x) {
    if (x == 0) {
        return 1.0;
    }
    if (x <= -SINC_TAPS || x >= SINC_TAPS) {
        return 0.0;
    }
    double px = 3.14159265358979323846 * x;
    return SINC_TAPS * sin(px) * sin(px / SINC_TAPS) / (px * px);
}

// The point of the screen at x (a fractional sample index) from the samples
// read, NAN outside them
static void interpolate(uint8_t channel, double x, float *min, float *max) {
    const scope_record_t *record = &job.record;
    const int16_t *samples = job.sparse_samples[channel];
    double local = x - job.first;
    double count = (double)job.next - job.first;
    if (local < 0 || local > count - 1 || x > (double)record->length - 1) {
        *min = *max = NAN;
        return;
    }

    bool full_rate = record->sample_rate >= SCOPE_MAX_SAMPLE_RATE * 0.999;
    if (record->peak && !full_rate) {
        // a sample of peak detect is the min and the max of an interval of
        // the ADC samples, k the interval from k to k + 1: the point has the
        // envelope of the intervals it overlaps
        double half_point = job.point_time / job.sample_time / 2;
        int first = (int)floor(local - half_point);
        int last = (int)ceil(local + half_point) - 1;
        if (first < 0) {
            first = 0;
        }
        if (last > (int)count - 1) {
            last = (int)count - 1;
        }
        if (last < first) {
            last = first;
        }
        int16_t low = INT16_MAX;
        int16_t high = INT16_MIN;
        for (int i = first; i <= last; i++) {
            for (int j = 2 * i; j <= 2 * i + 1; j++) {
                if (samples[j] < low) {
                    low = samples[j];
                }
                if (samples[j] > high) {
                    high = samples[j];
                }
            }
        }
        // an inverted channel swaps them
        float a = sample_to_volts(record, channel, low);
        float b = sample_to_volts(record, channel, high);
        *min = a < b ? a : b;
        *max = a < b ? b : a;
        return;
    }

    // sin(x)/x: a sample of the full rate is a sample of the ADC (the min and
    // the max of peak detect are the same)
    int stride = record->peak ? 2 : 1;
    int center = (int)floor(local);
    double sum = 0;
    double weights = 0;
    for (int i = center - SINC_TAPS + 1; i <= center + SINC_TAPS; i++) {
        if (i < 0 || i >= (int)count) {
            continue;
        }
        double weight = lanczos(local - i);
        sum += weight * samples[stride * i];
        weights += weight;
    }
    float value = sample_to_volts(record, channel, (float)(sum / weights));
    *min = *max = value;
}

// The points of the traces from what was read so far. final: the whole
// screen was read, the capture is averaged and measured.
static void job_take_points(bool final) {
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        scope.has_points[i] = (job.channels & (1 << i)) != 0;
        if (!scope.has_points[i]) {
            continue;
        }

        for (int j = 0; j < TRACE_POINTS; j++) {
            float min, max, mean;
            if (job.sparse) {
                double x = (job.screen_start + j * job.point_time - job.record.time_origin) / job.sample_time;
                interpolate(i, x, &min, &max);
                mean = (min + max) / 2;
                if (final && !isnan(mean)) {
                    if (job.record.peak) {
                        measure_add(i, min);
                        measure_add(i, max);
                    } else {
                        measure_add(i, mean);
                    }
                }
            } else if (job.point_count[i][j] == 0) {
                min = max = mean = NAN;
            } else {
                min = job.point_min[i][j];
                max = job.point_max[i][j];
                mean = job.point_sum[i][j] / job.point_count[i][j];
            }
            scope.point_min[i][j] = min;
            scope.point_max[i][j] = max;
            scope.point_mean[i][j] = mean;
        }
    }

    if (!final) {
        return;
    }

    if (is_averaged()) {
        // an exponential average, the first captures with equal weights
        if (scope.averaged < (uint32_t)module_fields.average_count) {
            scope.averaged++;
        }
        for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
            if (!scope.has_points[i]) {
                continue;
            }
            for (int j = 0; j < TRACE_POINTS; j++) {
                float mean = scope.point_mean[i][j];
                float *average = &scope.average[i][j];
                if (isnan(mean)) {
                    // keeps the average
                } else if (scope.averaged == 1 || isnan(*average)) {
                    *average = mean;
                } else {
                    *average += (mean - *average) / scope.averaged;
                }
                scope.point_min[i][j] = *average;
                scope.point_max[i][j] = *average;
            }

            begin_measurement(i, job.point_time, TRACE_POINTS);
            for (int j = 0; j < TRACE_POINTS; j++) {
                if (!isnan(scope.average[i][j])) {
                    measure_add(i, scope.average[i][j]);
                }
            }
        }
    }

    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        if (job.channels & (1 << i)) {
            measure_end(i);
        }
    }
    measure_update_fields();
}

// Reads the samples there are and the tick allows. True when the job is done.
static bool job_run(void) {
    uint32_t available = job.record.length;
    if (job.capture && hw_acquisition_get_state() != HW_STATE_DONE) {
        available = hw_acquisition_get_written();
    }
    uint32_t limit = job.end < available ? job.end : available;

    int budget = SAMPLES_PER_TICK;
    while (job.next < limit && budget > 0) {
        uint32_t count = limit - job.next;
        if (count > CHUNK_SAMPLES) {
            count = CHUNK_SAMPLES;
        }
        for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
            if (job.channels & (1 << i)) {
                job_process_chunk(i, job.next, count);
                budget -= count;
            }
        }
        job.next += count;
    }

    if (job.next >= job.end) {
        job_take_points(true);
        build_traces();
        job.active = false;
        return true;
    }

    // a slow record is shown while it comes in, like a scan
    uint32_t now = hw_tick_ms();
    if (job.preview && !job.sparse && now - job.preview_ms >= PREVIEW_PERIOD_MS) {
        job.preview_ms = now;
        job_take_points(false);
        build_traces();
    }
    return false;
}

////////////////////////////////////////////////////////////////////////////////
// Acquisitions

static void roll_start(void);

static void arm(void) {
    get_acquisition(&scope.acquisition);
    apply_afe();
    job.active = false;
    scope.armed = true;
    scope.armed_ms = hw_tick_ms();
    scope.waiting = false;

    const acquisition_t *acquisition = &scope.acquisition;
    if (acquisition->roll) {
        roll_start();
        return;
    }

    uint8_t source = (uint8_t)module_fields.trigger_source;
    float hysteresis = module_fields.trigger_noise_reject ? TRIGGER_HYSTERESIS_NOISE_REJECT : TRIGGER_HYSTERESIS;
    hw_acquisition_t hw = {
        .channels = acquisition->channels,
        .mode = acquisition->mode,
        .decimation = acquisition->decimation,
        .length = acquisition->length,
        .pre_trigger = acquisition->pre_trigger,
        .trigger_source = source < NUM_CHANNELS ? source : HW_TRIGGER_SOURCE_EXT,
        .trigger_slope = get_trigger_slope(),
        .trigger_coupling = (hw_trigger_coupling_t)module_fields.trigger_coupling,
        .trigger_level = get_trigger_level_units(),
        .trigger_hysteresis = (int32_t)(hysteresis * HW_UNITS_PER_DIVISION),
        .trigger_holdoff = module_fields.trigger_holdoff,
    };
    hw_acquisition_start(&hw);
}

static void disarm(void) {
    if (!scope.armed) {
        return;
    }
    scope.armed = false;
    if (scope.acquisition.roll) {
        hw_roll_stop();
        return;
    }
    if (job.active && job.capture) {
        job.active = false;
    }
    hw_acquisition_stop();
    // the record of the last capture is in the memory again, or lost
    if (hw_acquisition_get_state() != HW_STATE_DONE) {
        scope.record.valid = false;
    }
}

// The record of the capture the FPGA has, with the trigger point to a
// fraction of an ADC sample
static void start_capture_job(void) {
    const acquisition_t *acquisition = &scope.acquisition;

    hw_trigger_info_t trigger;
    hw_acquisition_get_trigger(&trigger);
    double trigger_point = (double)trigger.adc_index;
    if (!trigger.forced && trigger.after != trigger.before) {
        double fraction = (double)(get_trigger_level_units() - trigger.before) / (trigger.after - trigger.before);
        if (fraction < 0) {
            fraction = 0;
        } else if (fraction > 1) {
            fraction = 1;
        }
        trigger_point = trigger.adc_index - 1 + fraction;
    }
    scope.last_forced = trigger.forced;

    scope_record_t record;
    memset(&record, 0, sizeof(record));
    record.valid = true;
    record.channels = acquisition->channels;
    record.peak = acquisition->mode == HW_ACQUIRE_PEAK;
    record.length = acquisition->length;
    record.sample_rate = acquisition->sample_rate;
    // a sample of a PEAK or HIGH_RES acquisition is of its whole interval: at
    // the middle of it
    double first_sample = acquisition->mode == HW_ACQUIRE_NORMAL ? 0 : (acquisition->decimation - 1) / 2.0;
    record.time_origin = (first_sample - trigger_point) / SCOPE_MAX_SAMPLE_RATE;
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        record.volts_per_unit[i] = module_fields.ch[i].scale / HW_UNITS_PER_DIVISION;
        record.offset[i] = get_afe_offset(i);
    }

    job_start(&record, true);
}

static void capture_done(void) {
    scope.record = job.record;
    scope.have_capture = true;
    scope.last_capture_ms = hw_tick_ms();
    scope.rate_count++;

    if (scope.ext_started) {
        scope.ext_started = false;
        bb3_trigger_finish();
    }

    if (autoscale_is_running()) {
        autoscale_on_capture();
    }
}

static void acquisition_tick(void) {
    if (!job.active) {
        hw_state_t state = hw_acquisition_get_state();
        if (state == HW_STATE_WAIT_TRIGGER) {
            uint32_t now = hw_tick_ms();
            if (!scope.waiting) {
                scope.waiting = true;
                scope.wait_start_ms = now;
            }
            // AUTO: with no trigger for a while, the scope shows what it has
            // (not in SINGLE: a single capture waits for its trigger)
            double screen_time = HORIZONTAL_DIVISIONS * (double)module_fields.timebase_scale;
            uint32_t timeout_ms = 100 + (uint32_t)(screen_time * 1000);
            if (module_fields.trigger_sweep == MODULE_ENUM_TRIGGER_SWEEP_AUTO &&
                module_fields.run_state == MODULE_ENUM_RUN_STATE_RUN &&
                now - scope.wait_start_ms >= timeout_ms) {
                hw_acquisition_force_trigger();
                state = hw_acquisition_get_state();
            }
        }
        if (state == HW_STATE_POST_TRIGGER || state == HW_STATE_DONE) {
            scope.waiting = false;
            start_capture_job();
        }
    }

    if (job.active && job_run()) {
        capture_done();
        if (module_fields.run_state == MODULE_ENUM_RUN_STATE_SINGLE) {
            module_fields.run_state = MODULE_ENUM_RUN_STATE_STOP;
            scope.armed = false;
        } else if (module_fields.run_state == MODULE_ENUM_RUN_STATE_RUN && !scope.settings_changed) {
            arm();
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Roll mode

static void roll_start(void) {
    clear_points();
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        scope.has_points[i] = (scope.acquisition.channels & (1 << i)) != 0;
    }
    scope.record.valid = false;
    scope.roll_measure_ms = hw_tick_ms();
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        measure_clear(i);
    }
    measure_update_fields();
    build_traces();
    hw_roll_start(scope.acquisition.channels, scope.acquisition.decimation);
}

static void roll_measure(void) {
    float point_time = HORIZONTAL_DIVISIONS * module_fields.timebase_scale / POINT_INTERVALS;
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        if (!scope.has_points[i]) {
            measure_clear(i);
            continue;
        }
        begin_measurement(i, point_time / 2, 2 * TRACE_POINTS);
        for (int j = 0; j < TRACE_POINTS; j++) {
            if (!isnan(scope.point_min[i][j])) {
                measure_add(i, scope.point_min[i][j]);
                measure_add(i, scope.point_max[i][j]);
            }
        }
        measure_end(i);
    }
    measure_update_fields();
}

static void roll_tick(void) {
    uint32_t count = hw_roll_available();
    if (count > 0) {
        if (count > TRACE_POINTS) {
            hw_roll_consume(count - TRACE_POINTS);
            count = TRACE_POINTS;
        }

        static int16_t pairs[2 * TRACE_POINTS];
        for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
            if (!scope.has_points[i]) {
                continue;
            }
            hw_roll_read(i, count, pairs);

            // the trace moves left, the new points come in at the right
            memmove(scope.point_min[i], scope.point_min[i] + count, (TRACE_POINTS - count) * sizeof(float));
            memmove(scope.point_max[i], scope.point_max[i] + count, (TRACE_POINTS - count) * sizeof(float));

            float volts_per_unit = module_fields.ch[i].scale / HW_UNITS_PER_DIVISION;
            float offset = get_afe_offset(i);
            float sign = module_fields.ch[i].invert ? -1.0f : 1.0f;
            for (uint32_t j = 0; j < count; j++) {
                float a = sign * (pairs[2 * j] * volts_per_unit - offset);
                float b = sign * (pairs[2 * j + 1] * volts_per_unit - offset);
                int k = TRACE_POINTS - count + j;
                scope.point_min[i][k] = a < b ? a : b;
                scope.point_max[i][k] = a < b ? b : a;
            }
        }
        hw_roll_consume(count);
        build_traces();
    }

    uint32_t now = hw_tick_ms();
    if (now - scope.roll_measure_ms >= ROLL_MEASURE_PERIOD_MS) {
        scope.roll_measure_ms = now;
        roll_measure();
    }
}

////////////////////////////////////////////////////////////////////////////////
// The fields the scope sets

static void update_status_fields(void) {
    uint32_t now = hw_tick_ms();

    int32_t status;
    if (module_fields.run_state == MODULE_ENUM_RUN_STATE_STOP) {
        status = MODULE_ENUM_ACQUISITION_STATUS_STOP;
    } else if (scope.acquisition.roll) {
        status = MODULE_ENUM_ACQUISITION_STATUS_ROLL;
    } else if (scope.have_capture && now - scope.last_capture_ms < STATUS_HOLD_MS) {
        status = scope.last_forced ? MODULE_ENUM_ACQUISITION_STATUS_AUTO : MODULE_ENUM_ACQUISITION_STATUS_TRIGGERED;
    } else {
        switch (hw_acquisition_get_state()) {
        case HW_STATE_WAIT_TRIGGER:
            status = MODULE_ENUM_ACQUISITION_STATUS_READY;
            break;
        case HW_STATE_POST_TRIGGER:
        case HW_STATE_DONE:
            status = MODULE_ENUM_ACQUISITION_STATUS_TRIGGERED;
            break;
        default:
            status = MODULE_ENUM_ACQUISITION_STATUS_ARM;
            break;
        }
    }
    module_fields.acq_status = status;

    if (now - scope.rate_start_ms >= 1000) {
        module_fields.capture_rate = (int32_t)(scope.rate_count * 1000 / (now - scope.rate_start_ms));
        scope.rate_start_ms = now;
        scope.rate_count = 0;
    }

    acquisition_t acquisition;
    get_acquisition(&acquisition);
    module_fields.sample_rate = (float)acquisition.sample_rate;
    module_fields.record_length = (int32_t)acquisition.length;

    // the markers of the trigger: the level at the right edge of the screen
    // (in divisions of the source channel), the trigger point at the top
    uint8_t source = (uint8_t)module_fields.trigger_source;
    if (source < NUM_CHANNELS) {
        module_fields.trigger_level_div = (module_fields.trigger_level + module_fields.ch[source].offset) / module_fields.ch[source].scale;
    } else {
        module_fields.trigger_level_div = 0;
    }
    module_fields.trigger_position_div = -module_fields.timebase_position / module_fields.timebase_scale;
}

////////////////////////////////////////////////////////////////////////////////
// The BB3+ trigger: with the source EXT, INITiate makes the scope a part of
// the trigger run, and the capture starts at the sync pulse of *TRG

static bb3_scpi_error_t trigger_initiate(uint32_t *channels) {
    *channels = 0;
    scope.ext_started = false;
    if (module_fields.trigger_source == TRIGGER_SOURCE_EXT && module_fields.run_state != MODULE_ENUM_RUN_STATE_STOP && !scope.acquisition.roll) {
        *channels = 1;
    }
    return 0;
}

static void trigger_start(void) {
    scope.ext_started = true;
    if (scope.armed && !scope.acquisition.roll) {
        hw_acquisition_trigger_at_pulse();
    }
}

static void trigger_abort(void) {
    scope.ext_started = false;
}

static const bb3_trigger_callbacks_t trigger_callbacks = {
    .initiate = trigger_initiate,
    .start = trigger_start,
    .abort = trigger_abort,
};

void scope_trigger_init(void) {
    bb3_trigger_init(&trigger_callbacks);
}

////////////////////////////////////////////////////////////////////////////////
// The scope

void scope_init(void) {
    memset(&scope, 0, sizeof(scope));
    memset(&job, 0, sizeof(job));
    clear_points();
    scope.rate_start_ms = hw_tick_ms();
    scope.settings_changed = true;
    build_traces();
}

void scope_on_settings_changed(void) {
    scope.settings_changed = true;
}

void scope_clear(void) {
    scope.averaged = 0;
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        for (int j = 0; j < TRACE_POINTS; j++) {
            scope.average[i][j] = NAN;
        }
    }
}

void scope_run(void) {
    module_fields.run_state = MODULE_ENUM_RUN_STATE_RUN;
    scope.settings_changed = true;
}

void scope_single(void) {
    module_fields.run_state = MODULE_ENUM_RUN_STATE_SINGLE;
    scope.settings_changed = true;
}

void scope_stop(void) {
    if (module_fields.run_state == MODULE_ENUM_RUN_STATE_STOP) {
        return;
    }
    module_fields.run_state = MODULE_ENUM_RUN_STATE_STOP;
    // a complete record that is being processed is the last capture
    if (scope.armed && !scope.acquisition.roll && job.active && job.capture && hw_acquisition_get_state() == HW_STATE_DONE) {
        scope.armed = false;
        return;
    }
    disarm();
}

void scope_force_trigger(void) {
    if (module_fields.run_state != MODULE_ENUM_RUN_STATE_STOP && scope.armed && !scope.acquisition.roll && !job.active) {
        hw_acquisition_force_trigger();
    }
}

const scope_record_t *scope_get_record(void) {
    return &scope.record;
}

bool scope_get_screen_points(uint8_t channel, const float **min, const float **max) {
    if (channel >= NUM_CHANNELS || !scope.has_points[channel]) {
        return false;
    }
    *min = scope.point_min[channel];
    *max = scope.point_max[channel];
    return true;
}

void scope_read_record(uint8_t channel, uint32_t first, uint32_t count, int16_t *samples) {
    hw_memory_read(channel, first, count, samples);
}

void scope_tick(void) {
    if (autoscale_is_running()) {
        autoscale_tick();
    }

    bool stopped = module_fields.run_state == MODULE_ENUM_RUN_STATE_STOP;
    // a stopped scope that still processes its last capture takes the new
    // settings after it
    if (scope.settings_changed && !(stopped && job.active && job.capture)) {
        scope.settings_changed = false;
        scope_clear();
        disarm();
        if (!stopped) {
            arm();
        } else if (scope.record.valid) {
            // the record again, with the new settings
            job_start(&scope.record, false);
        } else {
            // no record: a channel turned off goes away, the others stay
            for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
                if (!module_fields.ch[i].enabled) {
                    scope.has_points[i] = false;
                }
            }
            build_traces();
        }
    }

    if (module_fields.run_state == MODULE_ENUM_RUN_STATE_STOP || !scope.armed) {
        if (job.active && job_run() && job.capture) {
            capture_done();
        }
    } else if (scope.acquisition.roll) {
        roll_tick();
    } else {
        acquisition_tick();
    }

    publish();
    update_status_fields();
}
