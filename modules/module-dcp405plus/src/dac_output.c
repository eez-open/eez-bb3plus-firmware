/*
 * EEZ DIB DCP405+ firmware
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

#include "module.h"
#include "channel.h"
#include "hw.h"
#include "dac_output.h"

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// DAC output execution (FIXED / RAMP / WAVEFORM), driven by TIM6 every
// DAC_TICK_PERIOD_SEC.
//
// The channel core (main loop) sets what a DAC outputs with the hw_set_...
// functions below. dac_tick() (TIM6's period-elapsed callback, see dac.c) calls
// dac_compute_values(), the only place that advances a ramp or a waveform, so
// the DAC timing doesn't depend on anything else the main loop is doing.

#define DAC_TICKS_PER_SECOND (1.0f / DAC_TICK_PERIOD_SEC)

enum {
    DAC_MODE_FIXED,
    DAC_MODE_RAMP,
    DAC_MODE_WAVEFORM
};

typedef struct {
    uint8_t mode;            // DAC_MODE_...
    uint16_t value;          // FIXED, and where RAMP ends
    float ramp_delay;        // s
    float ramp_duration;     // s
    uint32_t ramp_ticks;     // since the ramp was set
    bb3_waveform_t waveform; // amplitude and offset in DAC codes
} dac_state_t;

// by CH_RESOURCE_..., they start as FIXED 0, as dac_init() sets the DACs
static dac_state_t dac_states[2];

// DAC ticks since hw_start_dac_waveforms()
static volatile uint32_t waveform_ticks;

// The DAC code in this tick
static uint16_t value_in_tick(const dac_state_t *state) {
    switch (state->mode) {
    case DAC_MODE_RAMP: {
        float elapsed = state->ramp_ticks * DAC_TICK_PERIOD_SEC;

        if (elapsed < state->ramp_delay) {
            return 0;
        }
        if (state->ramp_duration <= 0.0f || elapsed >= state->ramp_delay + state->ramp_duration) {
            return state->value;
        }
        return channel_dac_clamp(state->value * (elapsed - state->ramp_delay) / state->ramp_duration);
    }

    case DAC_MODE_WAVEFORM:
        return channel_dac_clamp(bb3_waveform_get_value(&state->waveform, waveform_ticks));

    default:
        return state->value;
    }
}

// The DAC code in this tick, the ramp (if any) advances by one tick
static uint16_t compute_value(dac_state_t *state) {
    uint16_t value = value_in_tick(state);
    if (state->mode == DAC_MODE_RAMP) {
        state->ramp_ticks++;
    }
    return value;
}

uint16_t dac_get_value(uint8_t resource) {
    return value_in_tick(&dac_states[resource]);
}

void dac_compute_values(uint16_t *u_dac, uint16_t *i_dac) {
    *u_dac = compute_value(&dac_states[CH_RESOURCE_U]);
    *i_dac = compute_value(&dac_states[CH_RESOURCE_I]);
    waveform_ticks++;
}

////////////////////////////////////////////////////////////////////////////////
// The channel core (channel.h). hw_lock_dac_tick keeps the DAC tick from
// reading a half-written state.

static void set_fixed(dac_state_t *state, uint16_t value) {
    hw_lock_dac_tick();
    state->mode = DAC_MODE_FIXED;
    state->value = value;
    hw_unlock_dac_tick();
}

void hw_set_u_dac(uint16_t value) {
    set_fixed(&dac_states[CH_RESOURCE_U], value);
}

void hw_set_i_dac(uint16_t value) {
    set_fixed(&dac_states[CH_RESOURCE_I], value);
}

void hw_set_dac_ramp(uint8_t resource, float delay, float duration, uint16_t value) {
    dac_state_t *state = &dac_states[resource];
    hw_lock_dac_tick();
    state->mode = DAC_MODE_RAMP;
    state->value = value;
    state->ramp_delay = delay;
    state->ramp_duration = duration;
    state->ramp_ticks = 0;
    hw_unlock_dac_tick();
}

void hw_start_dac_waveforms(void) {
    hw_lock_dac_tick();
    waveform_ticks = 0;
    hw_unlock_dac_tick();
}

void hw_set_dac_waveform(uint8_t resource, const bb3_waveform_params_t *params) {
    dac_state_t *state = &dac_states[resource];
    hw_lock_dac_tick();
    if (state->mode == DAC_MODE_WAVEFORM) {
        bb3_waveform_update(&state->waveform, params);
    } else {
        state->mode = DAC_MODE_WAVEFORM;
        bb3_waveform_init(&state->waveform, params, DAC_TICKS_PER_SECOND);
    }
    hw_unlock_dac_tick();
}

bool hw_get_dac_waveform_value(uint8_t resource, const bb3_waveform_params_t *params, float *value) {
    if (dac_states[resource].mode != DAC_MODE_WAVEFORM) {
        return false;
    }
    bb3_waveform_t waveform;
    bb3_waveform_init(&waveform, params, DAC_TICKS_PER_SECOND);
    *value = bb3_waveform_get_value(&waveform, waveform_ticks);
    return true;
}

uint32_t hw_get_dac_waveform_tick(void) {
    return waveform_ticks;
}

bool hw_get_dac_waveform_code(uint8_t resource, uint32_t tick, uint16_t *code) {
    if (dac_states[resource].mode != DAC_MODE_WAVEFORM) {
        return false;
    }
    *code = channel_dac_clamp(bb3_waveform_get_value(&dac_states[resource].waveform, tick));
    return true;
}
