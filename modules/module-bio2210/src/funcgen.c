/*
 * EEZ DIB BIO2210 firmware
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <string.h>

#include "module.h"
#include "hw.h"
#include "aout.h"
#include "funcgen.h"
#include "ioexp.h"
#include "pins.h"
#include "pulse.h"

////////////////////////////////////////////////////////////////////////////////
// Function generator, with the waveforms and the parameters of the BB3 MIO168.
//
// The waveforms run from the trigger start until ABORt, the BB3+ trigger
// drives them with the internal SCPI commands (see "Trigger" in
// docs/module_protocol.md): INITiate, *TRG (the waveforms start at the sync
// pulse that follows the next SYNC record, together with the other
// modules), ABORt. The runtime keeps the trigger state and calls the trigger
// callbacks of this file (bb3_trigger_init in funcgen_init).
//
// What makes the waveforms:
//   analog outputs   HW_DAC_RATE codes per second from a table of one period, the DMA
//                    gives them to the DAC (hw_dac_run)
//   digital outputs  above SAMPLED_MAX_FREQUENCY the timers (hw_pulse_write), below it the
//                    sample timer interrupt (FUNCGEN_SAMPLE_RATE, funcgen_on_sample)
//   switches         the main loop (funcgen_tick), by the number of the sample
//
// All of them count the phase from the same time (origin), so the waveforms with the same
// frequency stay their phase shift apart, and a waveform doesn't restart when its
// parameters change. The timers have a period of a whole number of cycles, the analog
// outputs take the same period above SAMPLED_MAX_FREQUENCY. Below it the frequency is
// exact, as on the other modules.
#define SAMPLED_MAX_FREQUENCY 200.0f

typedef struct {
    bb3_trigger_mode_t trigger_mode;
    bb3_waveform_params_t params;
} resource_t;

static resource_t resources[FUNCGEN_NUM_RESOURCES];

// DOUT state when not driven by the function generator
static uint8_t dout_fixed_state;

// the pins the module drives (dout_set_driven_pins) and their state
static uint8_t dout_driven_mask;
static uint8_t dout_driven_state;

// the state of the pins the function generator doesn't drive, from the above
static volatile uint8_t dout_base_state;

// BB3+ inhibit (dout_set_inhibited): all the digital outputs low, the state is
// kept
static volatile bool dout_inhibited;

// the resources that run, a bit for each
static uint32_t running;
// the time (hw_get_cycles) of the phase 0
static uint64_t origin;

static bool is_digital(uint8_t resource) {
    return resource < FUNCGEN_RESOURCE_AOUT1 || resource >= FUNCGEN_RESOURCE_SWITCH1;
}

static bool is_dout(uint8_t resource) {
    return resource < FUNCGEN_RESOURCE_AOUT1;
}

static bool is_switch(uint8_t resource) {
    return resource >= FUNCGEN_RESOURCE_SWITCH1;
}

static uint8_t get_aout(uint8_t resource) {
    return resource - FUNCGEN_RESOURCE_AOUT1;
}

// the running ones of the count resources from the first one, bit 0 - the first one
static uint8_t get_running(uint8_t first, uint8_t count) {
    return (uint8_t)((running >> first) & ((1U << count) - 1));
}

static uint8_t get_running_douts(void) {
    return get_running(FUNCGEN_RESOURCE_DOUT1, NUM_DOUT);
}

////////////////////////////////////////////////////////////////////////////////
// The digital outputs that the sample timer interrupt writes. It has a copy of their
// waveforms, made in the main loop and changed with the interrupt masked.

typedef struct {
    uint8_t douts;
    bb3_waveform_t waves[NUM_DOUT];
} samples_t;

static samples_t samples[2];
static samples_t *volatile current_samples = &samples[0];

// the last bits from the interrupt, only of its outputs
static volatile uint8_t sampled_bits;

// samples since the trigger start, counted by the interrupt (the main loop
// resets it while the timer is stopped)
static volatile uint32_t sample_count;

static uint8_t get_dout_state(uint8_t sampled) {
    return dout_inhibited ? 0 : (uint8_t)((dout_base_state & ~sampled) | (sampled_bits & sampled));
}

void funcgen_on_sample(void) {
    const samples_t *s = current_samples;
    uint32_t n = sample_count;
    sample_count = n + 1;

    if (s->douts) {
        uint8_t bits = 0;
        for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
            if (s->douts & (1 << pin) && bb3_waveform_get_value(&s->waves[pin], n) > 0.5f) {
                bits |= 1 << pin;
            }
        }
        sampled_bits = bits;
        hw_dout_write(get_dout_state(s->douts));
    }
}

////////////////////////////////////////////////////////////////////////////////
// The analog outputs: one period of the waveform as straight segments between the codes
// of the DAC, with the calibration. The interrupt of the DAC takes the codes from it by
// the phase. The jumps of the sawtooth and the corners of the other waveforms are between
// two segments, the ones of SQUARE and PULSE are at any phase and have no segments.

#define SEGMENT_BITS 9
#define NUM_SEGMENTS (1U << SEGMENT_BITS)

typedef struct {
    // the whole range of the 64 bits is one period
    uint64_t start_phase;
    uint64_t phase_step;
    // DC, SQUARE and PULSE: the code high while the upper half of the phase is below edge
    bool is_square;
    uint32_t edge;
    uint16_t high;
    uint16_t low;
    // the others, in 1/65536 of a code: at the start of the segment, and how much it
    // changes in it
    struct {
        int32_t code;
        int32_t change;
    } segments[NUM_SEGMENTS];
} aout_wave_t;

// the one in use and the one for the next change
static aout_wave_t aout_waves[NUM_AOUT][2];
static const aout_wave_t *volatile current_aout_waves[NUM_AOUT];
// for funcgen_get_value: sampled AOUT_POINTS times in a period, without the phase shift
static bb3_waveform_t aout_shapes[NUM_AOUT];
#define AOUT_POINT_BITS 17
#define AOUT_POINTS (1U << AOUT_POINT_BITS)
#define POINTS_PER_SEGMENT (AOUT_POINTS / NUM_SEGMENTS)

void funcgen_get_codes(uint8_t aout, uint64_t first, uint16_t *codes, uint32_t count) {
    const aout_wave_t *wave = current_aout_waves[aout];
    uint64_t step = wave->phase_step;
    uint64_t phase = wave->start_phase + first * step;

    if (wave->is_square) {
        for (uint32_t i = 0; i < count; i++) {
            codes[i] = (uint32_t)(phase >> 32) < wave->edge ? wave->high : wave->low;
            phase += step;
        }
        return;
    }

    for (uint32_t i = 0; i < count; i++) {
        uint32_t p = (uint32_t)(phase >> 32);
        uint32_t segment = p >> (32 - SEGMENT_BITS);
        // the place in the segment, 16 bits
        uint32_t place = (p >> (32 - SEGMENT_BITS - 16)) & 0xFFFF;
        int32_t code = wave->segments[segment].code + (int32_t)(((int64_t)wave->segments[segment].change * place) >> 16);
        codes[i] = (uint16_t)(code >> 16);
        phase += step;
    }
}

#define FUNCGEN_FREQUENCY_DEF 10.0f
#define FUNCGEN_DUTY_DEF 25.0f

// Hz. The timers would go above 1 MHz, the output buffer to ~3.5 MHz. The op-amp of an
// analog output has -2 dB at 100 kHz (10 V steps take 2 us). Each change of the switches is
// a transfer on the I2C bus, 0.3 ms.
#define FUNCGEN_FREQUENCY_MIN 0.01f
#define FUNCGEN_DOUT_FREQUENCY_MAX PULSE_MAX_FREQUENCY
#define FUNCGEN_AOUT_FREQUENCY_MAX 100000.0f
#define FUNCGEN_SWITCH_FREQUENCY_MAX 100.0f

static void get_frequency_limits(uint8_t resource, float *min, float *max) {
    *min = FUNCGEN_FREQUENCY_MIN;
    *max = is_dout(resource) ? FUNCGEN_DOUT_FREQUENCY_MAX : is_switch(resource) ? FUNCGEN_SWITCH_FREQUENCY_MAX : FUNCGEN_AOUT_FREQUENCY_MAX;
}

static void get_amplitude_limits(uint8_t resource, float *min, float *max) {
    if (is_digital(resource)) {
        *min = 0;
        *max = 1.0f;
    } else {
        *min = AOUT_MIN;
        *max = AOUT_MAX;
    }
}

static void set_default_params(uint8_t resource) {
    float min, max;
    get_amplitude_limits(resource, &min, &max);

    bb3_waveform_params_t *params = &resources[resource].params;
    params->waveform = is_digital(resource) ? BB3_WAVEFORM_SQUARE : BB3_WAVEFORM_DC;
    params->frequency = FUNCGEN_FREQUENCY_DEF;
    params->phase_shift = 0;
    bb3_waveform_set_range(params, min, max);
    params->duty = FUNCGEN_DUTY_DEF;
}

void funcgen_get_limits(uint8_t resource, uint8_t parameter, float *min, float *max, float *def) {
    switch (parameter) {
    case FUNCGEN_PARAMETER_FREQUENCY:
        get_frequency_limits(resource, min, max);
        *def = FUNCGEN_FREQUENCY_DEF;
        break;
    case FUNCGEN_PARAMETER_PHASE_SHIFT:
        *min = 0;
        *max = 360.0f;
        *def = 0;
        break;
    case FUNCGEN_PARAMETER_AMPLITUDE:
        get_amplitude_limits(resource, min, max);
        *def = (*min + *max) / 2.0f;
        break;
    case FUNCGEN_PARAMETER_OFFSET:
        get_amplitude_limits(resource, min, max);
        *def = 0;
        break;
    default:
        *min = 0;
        *max = 100.0f;
        *def = FUNCGEN_DUTY_DEF;
        break;
    }
}

////////////////////////////////////////////////////////////////////////////////
// Running

// the waveform as funcgen_on_sample and funcgen_tick take it
static void init_wave(uint8_t resource, bb3_waveform_t *wave) {
    bb3_waveform_init(wave, &resources[resource].params, FUNCGEN_SAMPLE_RATE);
}

// Writes the digital outputs from the main loop
static void write_dout(void) {
    hw_funcgen_timer_lock();
    dout_base_state = (uint8_t)((dout_fixed_state & ~dout_driven_mask) | (dout_driven_state & dout_driven_mask));
    hw_dout_write(get_dout_state(current_samples->douts));
    hw_funcgen_timer_unlock();
}

// The digital outputs with the pulses of the timers
static uint8_t pulse_douts;

static bool has_pulses(uint8_t resource) {
    const bb3_waveform_params_t *params = &resources[resource].params;
    float min, max;
    bb3_waveform_get_range(params, &min, &max);
    // with both levels on the same side of 0.5 there are no pulses, also with DC
    return params->frequency > SAMPLED_MAX_FREQUENCY && min <= 0.5f && max > 0.5f && params->waveform != BB3_WAVEFORM_DC;
}

static void get_pulse(uint8_t resource, hw_pulse_t *pulse) {
    const bb3_waveform_params_t *params = &resources[resource].params;
    pulse_set_frequency(pulse, params->frequency);
    pulse_set_duty(pulse, params->waveform == BB3_WAVEFORM_SQUARE ? 50.0f : params->duty);
    bb3_waveform_t wave;
    init_wave(resource, &wave);
    pulse->start = (uint32_t)(((uint64_t)bb3_waveform_get_phase(&wave, 0) * pulse->period) >> 32);
}

// The digital outputs that run now, after a change: the timers and the samples
static void update_douts(void) {
    uint8_t douts = get_running_douts();

    uint8_t pulses = 0;
    for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
        if (douts & (1 << pin) && has_pulses(FUNCGEN_RESOURCE_DOUT1 + pin)) {
            hw_pulse_t pulse;
            get_pulse(FUNCGEN_RESOURCE_DOUT1 + pin, &pulse);
            hw_pulse_write(pin, &pulse, origin);
            pulses |= 1 << pin;
        }
    }

    samples_t *new_samples = current_samples == &samples[0] ? &samples[1] : &samples[0];
    new_samples->douts = douts & ~pulses;
    for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
        if (new_samples->douts & (1 << pin)) {
            init_wave(FUNCGEN_RESOURCE_DOUT1 + pin, &new_samples->waves[pin]);
        }
    }
    hw_funcgen_timer_lock();
    current_samples = new_samples;
    hw_funcgen_timer_unlock();
    // the pins that stopped get the fixed state
    write_dout();

    pins_set_funcgen_pulses(pulses);
    for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
        if (pulse_douts & ~pulses & (1 << pin)) {
            hw_pulse_stop(pin);
        }
    }
    pulse_douts = pulses;
}

// A period of so many cycles of HW_CLOCK (more than the ones of a code), as the step of
// the phase from one code of the DAC to the next: 2^64 * cycles of a code / cycles. It is
// rounded up, so a code exactly at an edge is the one after the edge.
static uint64_t get_code_step(uint32_t cycles) {
    uint64_t code_cycles = (uint64_t)(HW_CLOCK / HW_DAC_RATE) << 32;
    uint64_t upper = code_cycles / cycles;
    uint64_t rest = code_cycles % cycles;
    return (upper << 32) + ((rest << 32) + cycles - 1) / cycles;
}

static void make_aout_wave(uint8_t aout) {
    const bb3_waveform_params_t *params = &resources[FUNCGEN_RESOURCE_AOUT1 + aout].params;
    aout_wave_t *wave = current_aout_waves[aout] == &aout_waves[aout][0] ? &aout_waves[aout][1] : &aout_waves[aout][0];

    // the phase of the samples, and its step, or the period of the timers
    bb3_waveform_t sampled;
    init_wave(FUNCGEN_RESOURCE_AOUT1 + aout, &sampled);
    uint32_t start_phase = bb3_waveform_get_phase(&sampled, 0);
    wave->start_phase = (uint64_t)start_phase << 32;
    if (params->frequency > SAMPLED_MAX_FREQUENCY) {
        hw_pulse_t pulse;
        pulse_set_frequency(&pulse, params->frequency);
        wave->phase_step = get_code_step(pulse_get_cycles(&pulse));
    } else {
        uint32_t step = bb3_waveform_get_phase(&sampled, 1) - start_phase;
        uint32_t codes = HW_DAC_RATE / FUNCGEN_SAMPLE_RATE;
        wave->phase_step = (((uint64_t)step << 32) + codes - 1) / codes;
    }

    bb3_waveform_params_t shape_params = *params;
    shape_params.phase_shift = 0;
    bb3_waveform_t *shape = &aout_shapes[aout];
    bb3_waveform_init(shape, &shape_params, params->frequency * AOUT_POINTS);

    wave->is_square = params->waveform == BB3_WAVEFORM_DC || params->waveform == BB3_WAVEFORM_SQUARE || params->waveform == BB3_WAVEFORM_PULSE;
    if (wave->is_square) {
        float min, max;
        bb3_waveform_get_range(params, &min, &max);
        float duty = params->waveform == BB3_WAVEFORM_PULSE ? params->duty : 50.0f;
        if (duty >= 100.0f) {
            // the edge would be at the whole period
            min = max;
        }
        wave->edge = duty >= 100.0f ? 0 : (uint32_t)(duty / 100.0f * 4294967296.0f);
        wave->high = (uint16_t)(aout_get_code(aout, max) + 0.5f);
        wave->low = (uint16_t)(aout_get_code(aout, min) + 0.5f);
    } else {
        for (uint32_t i = 0; i < NUM_SEGMENTS; i++) {
            // the last point is still before the jump at the end of the segment
            float first = aout_get_code(aout, bb3_waveform_get_value(shape, i * POINTS_PER_SEGMENT));
            float last = aout_get_code(aout, bb3_waveform_get_value(shape, (i + 1) * POINTS_PER_SEGMENT - 1));
            wave->segments[i].code = (int32_t)((first + 0.5f) * 65536.0f);
            wave->segments[i].change = (int32_t)((last - first) * (65536.0f * POINTS_PER_SEGMENT / (POINTS_PER_SEGMENT - 1)));
        }
    }

    current_aout_waves[aout] = wave;
}

// The analog outputs with other parameters than their waves have. A wave takes ~1 ms to
// make, so it is ready before the trigger starts, also after several changes at once.
static uint8_t changed_aouts;

void funcgen_update_aout(uint8_t aout) {
    changed_aouts |= 1 << aout;
}

static void make_changed_waves(void) {
    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        if (changed_aouts & (1 << aout)) {
            changed_aouts &= ~(1 << aout);
            make_aout_wave(aout);
        }
    }
}

// The switches: the main loop computes their state (funcgen_tick)
static bb3_waveform_t switch_waves[NUM_SWITCHES];

void funcgen_tick(void) {
    make_changed_waves();

    uint8_t switches = get_running(FUNCGEN_RESOURCE_SWITCH1, NUM_SWITCHES);
    if (switches) {
        uint32_t n = sample_count;
        uint8_t state = 0;
        for (uint8_t i = 0; i < NUM_SWITCHES; i++) {
            if (switches & (1 << i) && bb3_waveform_get_value(&switch_waves[i], n) > 0.5f) {
                state |= 1 << i;
            }
        }
        ioexp_set_funcgen(switches, state);
    }
}

// A running waveform gets the changed parameters immediately.
static void on_params_changed(uint8_t resource) {
    if (!is_digital(resource)) {
        funcgen_update_aout(get_aout(resource));
    } else if (funcgen_is_running(resource)) {
        if (is_dout(resource)) {
            update_douts();
        } else {
            init_wave(resource, &switch_waves[resource - FUNCGEN_RESOURCE_SWITCH1]);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Trigger callbacks (bb3_trigger_callbacks_t)

// the channel of the resource, for its status bits
static uint8_t get_channel(uint8_t resource) {
    return is_dout(resource) ? CHANNEL_DOUT :
        is_switch(resource) ? (uint8_t)(CHANNEL_SWITCH1 + resource - FUNCGEN_RESOURCE_SWITCH1) : (uint8_t)(CHANNEL_AOUT1 + get_aout(resource));
}

// INITiate: the channels with the resources in FUNCgen mode take part in the
// run, with none the state stays IDLE
static bb3_scpi_error_t initiate(uint32_t *channels) {
    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        if (resources[resource].trigger_mode == BB3_TRIGGER_MODE_FUNCGEN) {
            *channels |= 1U << get_channel(resource);
        }
    }
    return 0;
}

// The trigger start, the state is EXECUTING: the waveforms run until ABORt,
// they never finish
static void start(void) {
    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        if (resources[resource].trigger_mode == BB3_TRIGGER_MODE_FUNCGEN) {
            running |= 1U << resource;
            if (is_switch(resource)) {
                init_wave(resource, &switch_waves[resource - FUNCGEN_RESOURCE_SWITCH1]);
            }
        }
    }
    make_changed_waves();

    // the analog outputs need some time for their first codes, the others start with them
    uint8_t aouts = get_running(FUNCGEN_RESOURCE_AOUT1, NUM_AOUT);
    origin = hw_get_cycles() + (aouts ? HW_DAC_START_CYCLES : 0);
    aout_run_funcgen(aouts, origin);
    sample_count = 0;
    hw_funcgen_timer_enable(running != 0);
    update_douts();
}

// ABORt, the state is IDLE: the waveforms stop
static void abort_run(void) {
    running = 0;
    hw_funcgen_timer_enable(false);
    aout_run_funcgen(0, 0);
    update_douts();
    ioexp_set_funcgen(0, 0);
}

static const bb3_trigger_callbacks_t trigger_callbacks = {
    .initiate = initiate,
    .start = start,
    .abort = abort_run,
};

////////////////////////////////////////////////////////////////////////////////

void funcgen_init(void) {
    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        resources[resource].trigger_mode = BB3_TRIGGER_MODE_FIXED;
        set_default_params(resource);
    }
    changed_aouts = (1 << NUM_AOUT) - 1;
    running = 0;
    memset(samples, 0, sizeof(samples));
    current_samples = &samples[0];
    pulse_douts = 0;
    dout_fixed_state = 0;
    dout_driven_mask = 0;
    dout_inhibited = false;
    write_dout();
    bb3_trigger_init(&trigger_callbacks);
}

void funcgen_reset(void) {
    bb3_trigger_abort();
    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        funcgen_set_trigger_mode(resource, BB3_TRIGGER_MODE_FIXED);
        set_default_params(resource);
        on_params_changed(resource);
    }
}

bool funcgen_is_running(uint8_t resource) {
    return (running >> resource) & 1;
}

bb3_trigger_mode_t funcgen_get_trigger_mode(uint8_t resource) {
    return resources[resource].trigger_mode;
}

bb3_scpi_error_t funcgen_set_trigger_mode(uint8_t resource, bb3_trigger_mode_t mode) {
    if (bb3_trigger_is_locked()) {
        return BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER;
    }
    if (is_dout(resource)) {
        if (mode == BB3_TRIGGER_MODE_FUNCGEN) {
            bb3_scpi_error_t error = pins_take(resource, PIN_USER_FUNCGEN);
            if (error) {
                return error;
            }
        } else {
            pins_release(resource, PIN_USER_FUNCGEN);
        }
    }
    resources[resource].trigger_mode = mode;
    return 0;
}

const bb3_waveform_params_t *funcgen_get_params(uint8_t resource) {
    return &resources[resource].params;
}

bb3_scpi_error_t funcgen_set_waveform(uint8_t resource, bb3_waveform_shape_t waveform) {
    bb3_waveform_params_t *params = &resources[resource].params;
    if (params->waveform == waveform) {
        return 0;
    }

    if (is_digital(resource)) {
        // low and high, the amplitude and the offset stay
        if (waveform != BB3_WAVEFORM_DC && waveform != BB3_WAVEFORM_SQUARE && waveform != BB3_WAVEFORM_PULSE) {
            return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
        }
        params->waveform = waveform;
    } else {
        bb3_waveform_set_shape(params, waveform);
    }

    on_params_changed(resource);
    return 0;
}

bb3_scpi_error_t funcgen_set_frequency(uint8_t resource, double frequency) {
    float min, max;
    get_frequency_limits(resource, &min, &max);
    if (!(frequency >= min - 1E-6 && frequency <= max + 1E-6)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    resources[resource].params.frequency = (float)frequency;
    on_params_changed(resource);
    return 0;
}

bb3_scpi_error_t funcgen_set_phase_shift(uint8_t resource, double phase_shift) {
    if (!(phase_shift >= 0 && phase_shift <= 360.0)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    resources[resource].params.phase_shift = (float)phase_shift;
    on_params_changed(resource);
    return 0;
}

// The new parameters, if the waveform stays within the limits of the resource
static bb3_scpi_error_t set_params(uint8_t resource, const bb3_waveform_params_t *params) {
    float min, max;
    get_amplitude_limits(resource, &min, &max);
    if (!bb3_waveform_is_in_range(params, min, max)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }

    resources[resource].params = *params;
    on_params_changed(resource);
    return 0;
}

bb3_scpi_error_t funcgen_set_amplitude(uint8_t resource, double amplitude) {
    bb3_waveform_params_t params = resources[resource].params;
    params.amplitude = (float)amplitude;
    return set_params(resource, &params);
}

bb3_scpi_error_t funcgen_set_offset(uint8_t resource, double offset) {
    bb3_waveform_params_t params = resources[resource].params;

    if (params.waveform == BB3_WAVEFORM_DC) {
        return BB3_SCPI_ERROR_EXECUTION_ERROR;
    }

    params.offset = (float)offset;
    return set_params(resource, &params);
}

bb3_scpi_error_t funcgen_set_duty(uint8_t resource, double duty) {
    if (!(duty >= 0 && duty <= 100.0)) {
        return BB3_SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    resources[resource].params.duty = (float)duty;
    on_params_changed(resource);
    return 0;
}

////////////////////////////////////////////////////////////////////////////////

void dout_set_fixed_state(uint8_t state) {
    dout_fixed_state = state;
    write_dout();
}

void dout_set_driven_pins(uint8_t mask, uint8_t state) {
    dout_driven_mask = mask;
    dout_driven_state = state;
    write_dout();
}

void dout_set_inhibited(bool inhibited) {
    dout_inhibited = inhibited;
    write_dout();
}

uint8_t dout_get_fixed_state(void) {
    return dout_fixed_state;
}

uint8_t funcgen_get_dout_mask(void) {
    return get_running_douts();
}

// the pins the function generator drives as they are now, the others low
static uint8_t get_funcgen_bits(void) {
    uint8_t bits = sampled_bits & current_samples->douts;
    if (pulse_douts) {
        bits |= hw_dout_read() & pulse_douts;
    }
    return bits;
}

uint8_t dout_get_output_state(void) {
    return (uint8_t)((dout_fixed_state & ~get_running_douts()) | get_funcgen_bits());
}

bool funcgen_get_value(uint8_t resource, float *value) {
    if (!funcgen_is_running(resource)) {
        return false;
    }
    if (is_dout(resource)) {
        *value = (get_funcgen_bits() >> resource) & 1 ? 1.0f : 0.0f;
    } else if (is_switch(resource)) {
        *value = (ioexp_get_output() >> (resource - FUNCGEN_RESOURCE_SWITCH1)) & 1 ? 1.0f : 0.0f;
    } else {
        uint8_t aout = get_aout(resource);
        const aout_wave_t *wave = current_aout_waves[aout];
        uint64_t code = (hw_get_cycles() - origin) / (HW_CLOCK / HW_DAC_RATE);
        uint64_t phase = wave->start_phase + code * wave->phase_step;
        *value = bb3_waveform_get_value(&aout_shapes[aout], (uint32_t)(phase >> (64 - AOUT_POINT_BITS)));
    }
    return true;
}
