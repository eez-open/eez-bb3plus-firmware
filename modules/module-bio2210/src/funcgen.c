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
#include "pins.h"

////////////////////////////////////////////////////////////////////////////////
// Function generator, with the waveforms and the parameters of the BB3 MIO168.
//
// The waveforms run from the trigger start until ABORt, the BB3+ trigger
// drives them with the internal SCPI commands (see "Trigger" in
// docs/module_protocol.md): INITiate, *TRG (the waveforms start at the sync
// pulse that follows the next SYNC record, together with the other
// modules), ABORt. The runtime keeps the trigger state and calls the trigger
// callbacks of this file (bb3_trigger_init in funcgen_init). The sample timer
// interrupt (FUNCGEN_SAMPLE_RATE) calls funcgen_on_sample(): all the running
// outputs are written.
//
// The interrupt uses a snapshot of the running waveforms (run_t), built in
// the main loop and swapped with the interrupt masked, so the parameters can
// be changed while running. The value of a waveform comes from the number of
// the sample since the trigger start (bb3_waveform_get_value), so a waveform
// doesn't restart when its parameters change.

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

////////////////////////////////////////////////////////////////////////////////
// Snapshot of the running waveforms, used by the interrupt

typedef struct {
    // running resources
    bool running[FUNCGEN_NUM_RESOURCES];

    bb3_waveform_t waves[FUNCGEN_NUM_RESOURCES];

    // digital outputs driven by the function generator
    uint8_t dout_mask;

    // analog outputs driven by the function generator
    uint8_t aout_mask;
} run_t;

static run_t runs[2];
static run_t *volatile current_run = &runs[0];

// last DOUT bits computed by the interrupt (only the dout_mask bits)
static volatile uint8_t dout_funcgen_bits;

// last analog output values computed by the interrupt
static volatile float aout_funcgen_values[NUM_AOUT];

// samples since the trigger start, counted by the interrupt (the main loop
// resets it while the timer is stopped)
static volatile uint32_t sample_count;

////////////////////////////////////////////////////////////////////////////////

static uint8_t get_dout_state(uint8_t funcgen_mask) {
    return dout_inhibited ? 0 : (uint8_t)((dout_base_state & ~funcgen_mask) | (dout_funcgen_bits & funcgen_mask));
}

void funcgen_on_sample(void) {
    const run_t *run = current_run;
    uint32_t n = sample_count++;

    if (run->dout_mask) {
        uint8_t bits = 0;
        for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
            if (run->dout_mask & (1 << pin) && bb3_waveform_get_value(&run->waves[FUNCGEN_RESOURCE_DOUT1 + pin], n) > 0.5f) {
                bits |= 1 << pin;
            }
        }
        dout_funcgen_bits = bits;
        hw_dout_write(get_dout_state(run->dout_mask));
    }

    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        if (run->aout_mask & (1 << aout)) {
            float value = bb3_waveform_get_value(&run->waves[FUNCGEN_RESOURCE_AOUT1 + aout], n);
            aout_funcgen_values[aout] = value;
            aout_funcgen_write(aout, value);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

static bool is_dout(uint8_t resource) {
    return resource < FUNCGEN_RESOURCE_AOUT1;
}

static uint8_t get_aout(uint8_t resource) {
    return resource - FUNCGEN_RESOURCE_AOUT1;
}

#define FUNCGEN_FREQUENCY_DEF 10.0f
#define FUNCGEN_DUTY_DEF 25.0f

// Hz: at least 5 samples in a period of a digital output, 50 of an analog one
#define FUNCGEN_FREQUENCY_MIN 0.01f
#define FUNCGEN_DOUT_FREQUENCY_MAX 10000.0f
#define FUNCGEN_AOUT_FREQUENCY_MAX 1000.0f

static void get_frequency_limits(uint8_t resource, float *min, float *max) {
    *min = FUNCGEN_FREQUENCY_MIN;
    *max = is_dout(resource) ? FUNCGEN_DOUT_FREQUENCY_MAX : FUNCGEN_AOUT_FREQUENCY_MAX;
}

static void get_amplitude_limits(uint8_t resource, float *min, float *max) {
    if (is_dout(resource)) {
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
    params->waveform = is_dout(resource) ? BB3_WAVEFORM_SQUARE : BB3_WAVEFORM_DC;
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

static bool should_run(uint8_t resource) {
    return bb3_trigger_get_state() == BB3_TRIGGER_STATE_EXECUTING && resources[resource].trigger_mode == BB3_TRIGGER_MODE_FUNCGEN;
}

// Writes the digital outputs from the main loop
static void write_dout(void) {
    hw_funcgen_timer_lock();
    dout_base_state = (uint8_t)((dout_fixed_state & ~dout_driven_mask) | (dout_driven_state & dout_driven_mask));
    hw_dout_write(get_dout_state(current_run->dout_mask));
    hw_funcgen_timer_unlock();
}

// Builds the snapshot of the waveforms that should run now and switches the
// interrupt to it.
static void update_run(void) {
    run_t *old_run = current_run;
    run_t *new_run = old_run == &runs[0] ? &runs[1] : &runs[0];

    memset(new_run, 0, sizeof(run_t));

    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        if (!should_run(resource)) {
            continue;
        }

        new_run->running[resource] = true;
        if (is_dout(resource)) {
            new_run->dout_mask |= 1 << resource;
        } else {
            new_run->aout_mask |= 1 << get_aout(resource);
        }
    }

    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        if (!new_run->running[resource]) {
            continue;
        }

        bb3_waveform_init(&new_run->waves[resource], &resources[resource].params, FUNCGEN_SAMPLE_RATE);
    }

    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        if (new_run->aout_mask & (1 << aout)) {
            aout_funcgen_begin(aout);
        }
    }

    bool running = new_run->dout_mask || new_run->aout_mask;

    // switch with the interrupt masked
    hw_funcgen_timer_lock();
    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        if (new_run->running[resource] && !is_dout(resource)) {
            // until the first sample is written
            aout_funcgen_values[get_aout(resource)] = bb3_waveform_get_value(&new_run->waves[resource], sample_count);
        }
    }
    current_run = new_run;
    hw_funcgen_timer_unlock();

    hw_funcgen_timer_enable(running);

    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        if (old_run->aout_mask & ~new_run->aout_mask & (1 << aout)) {
            aout_funcgen_end(aout);
        }
    }

    // pins that stopped get the fixed state
    write_dout();
}

// A running waveform gets the changed parameters immediately.
static void on_params_changed(uint8_t resource) {
    if (funcgen_is_running(resource)) {
        update_run();
    }
}

////////////////////////////////////////////////////////////////////////////////
// Trigger callbacks (bb3_trigger_callbacks_t)

// the channel of the resource, for its status bits
static uint8_t get_channel(uint8_t resource) {
    return is_dout(resource) ? CHANNEL_DOUT : (uint8_t)(CHANNEL_AOUT1 + get_aout(resource));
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
    // the timer is stopped until update_run()
    sample_count = 0;
    update_run();
}

// ABORt, the state is IDLE: the waveforms stop
static void abort_run(void) {
    update_run();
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
    memset(runs, 0, sizeof(runs));
    current_run = &runs[0];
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
    }
}

bool funcgen_is_running(uint8_t resource) {
    return resource < FUNCGEN_NUM_RESOURCES && current_run->running[resource];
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

    if (is_dout(resource)) {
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
    return current_run->dout_mask;
}

uint8_t dout_get_output_state(void) {
    uint8_t mask = current_run->dout_mask;
    return (uint8_t)((dout_fixed_state & ~mask) | (dout_funcgen_bits & mask));
}

bool funcgen_get_value(uint8_t resource, float *value) {
    if (!funcgen_is_running(resource)) {
        return false;
    }
    if (is_dout(resource)) {
        *value = (dout_funcgen_bits >> resource) & 1 ? 1.0f : 0.0f;
    } else {
        *value = aout_funcgen_values[get_aout(resource)];
    }
    return true;
}
