#include "dcp405.h"
#include "channel.h"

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
        return ch_dac_clamp(state->value * (elapsed - state->ramp_delay) / state->ramp_duration);
    }

    case DAC_MODE_WAVEFORM:
        return ch_dac_clamp(bb3_waveform_get_value(&state->waveform, waveform_ticks));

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
// The channel core (channel.h). DAC_COMMAND_LOCK keeps the DAC tick from
// reading a half-written state.

static void set_fixed(dac_state_t *state, uint16_t value) {
    DAC_COMMAND_LOCK();
    state->mode = DAC_MODE_FIXED;
    state->value = value;
    DAC_COMMAND_UNLOCK();
}

void hw_set_u_dac(uint16_t value) {
    set_fixed(&dac_states[CH_RESOURCE_U], value);
}

void hw_set_i_dac(uint16_t value) {
    set_fixed(&dac_states[CH_RESOURCE_I], value);
}

uint16_t hw_get_u_dac(void) {
    return global_vars.u_dac;
}

void hw_set_dac_ramp(uint8_t resource, float delay, float duration, uint16_t value) {
    dac_state_t *state = &dac_states[resource];
    DAC_COMMAND_LOCK();
    state->mode = DAC_MODE_RAMP;
    state->value = value;
    state->ramp_delay = delay;
    state->ramp_duration = duration;
    state->ramp_ticks = 0;
    DAC_COMMAND_UNLOCK();
}

void hw_set_dac_ramp_end(uint8_t resource, uint16_t value) {
    dac_state_t *state = &dac_states[resource];
    DAC_COMMAND_LOCK();
    if (state->mode == DAC_MODE_RAMP) {
        state->value = value;
    }
    DAC_COMMAND_UNLOCK();
}

void hw_start_dac_waveforms(void) {
    DAC_COMMAND_LOCK();
    waveform_ticks = 0;
    DAC_COMMAND_UNLOCK();
}

void hw_set_dac_waveform(uint8_t resource, const bb3_waveform_params_t *params) {
    dac_state_t *state = &dac_states[resource];
    DAC_COMMAND_LOCK();
    if (state->mode == DAC_MODE_WAVEFORM) {
        bb3_waveform_update(&state->waveform, params);
    } else {
        state->mode = DAC_MODE_WAVEFORM;
        bb3_waveform_init(&state->waveform, params, DAC_TICKS_PER_SECOND);
    }
    DAC_COMMAND_UNLOCK();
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
