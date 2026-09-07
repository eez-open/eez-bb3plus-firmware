#include "dcp405.h"

#include <string.h>
#include <math.h>

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// DAC output execution (FIXED / RAMP / WAVEFORM), driven by TIM6 every 250 us.
//
// on_frame_received() (main loop, whenever a U/I output field arrives from
// BB3+ over SPI1 or USB) only
// records *what* the master wants via dac_apply_u_command() /
// dac_apply_i_command(). dac_tick() (TIM6's period-elapsed callback, see
// HAL_TIM_PeriodElapsedCallback below) is the only place that advances a
// ramp/waveform and writes the DAC, so DAC timing no longer depends on when
// SPI packets happen to arrive or on anything else the main loop is doing -
// that's the whole point of moving this to a timer.

typedef struct {
    BB3_OutputValue command; // last command applied from the master, for edge detection

    uint32_t rampElapsedTicks;

    // in periods (bb3_waveform_shape)
    float waveformPhase0;
    float waveformDphase;
    uint32_t waveformTickCounter;
    // bb3_waveform_shape of the last DAC value, read by the main loop
    volatile float waveformShape;
} DacChannelState;

static DacChannelState g_uDacState;
static DacChannelState g_iDacState;

static uint16_t clamp_dac(int32_t value) {
    if (value < 0) {
        return 0;
    }
    if (value > 0xFFFF) {
        return 0xFFFF;
    }
    return (uint16_t)value;
}

// Called from on_frame_received() every time a U/I output field is received from the
// master. The master re-sends the *same* WAVEFORM command every tick for as
// long as the function generator is active (see
// GenericPowerChannel::updateFunctionGeneratorOutput) - it's a "this is what
// I want" level, not a one-shot "start" edge - so this must only reset the
// ramp/waveform execution state when the command actually changes, never on
// every call.
static void dac_apply_command(DacChannelState *state, const BB3_OutputValue *newCommand) {
    if (memcmp(&state->command, newCommand, sizeof(BB3_OutputValue)) == 0) {
        return;
    }

    // Keep dac_tick() (TIM6 ISR) from reading a half-updated command while
    // we're in the middle of writing these fields.
    DAC_COMMAND_LOCK();

    state->command = *newCommand;

    if (newCommand->mode == BB3_OUTPUT_VALUE_MODE_RAMP) {
        state->rampElapsedTicks = 0;
    } else if (newCommand->mode == BB3_OUTPUT_VALUE_MODE_WAVEFORM) {
        // DC is just a constant level. BB3+ folds it into this same formula
        // (offset_dac + amplitude_dac * shape / 2) by sending
        // waveform == BB3_WAVEFORM_DC (its shape is a constant 0),
        // amplitude_dac == 0 and offset_dac == the DC level - see
        // Sync::setVoltageWaveform on the BB3+ side - so there's no separate
        // DC case needed here.
        float phase0 = newCommand->waveform.phaseShift / 360.0f;
        state->waveformPhase0 = phase0 - floorf(phase0);
        state->waveformDphase = newCommand->waveform.frequency * DAC_TICK_PERIOD_SEC;
        state->waveformTickCounter = 0;
        state->waveformShape = bb3_waveform_shape(newCommand->waveform.waveform, state->waveformPhase0, newCommand->waveform.dutyCycle);
    }

    DAC_COMMAND_UNLOCK();
}

void dac_apply_u_command(const BB3_OutputValue *command) {
    dac_apply_command(&g_uDacState, command);
}

void dac_apply_i_command(const BB3_OutputValue *command) {
    dac_apply_command(&g_iDacState, command);
}

// Called every DAC tick from dac_tick(). Advances the ramp/waveform (if any)
// by one tick and returns the DAC code it should now output.
static uint16_t dac_compute_value(DacChannelState *state) {
    switch (state->command.mode) {

    case BB3_OUTPUT_VALUE_MODE_RAMP: {
        float delay = state->command.ramp.delay;
        float duration = state->command.ramp.duration;
        float target = (float)state->command.ramp.value_dac;
        float elapsed = state->rampElapsedTicks * DAC_TICK_PERIOD_SEC;
        state->rampElapsedTicks++;

        if (elapsed < delay) {
            return 0;
        }
        if (duration <= 0.0f || elapsed >= delay + duration) {
            return clamp_dac((int32_t)target);
        }
        return clamp_dac((int32_t)(target * (elapsed - delay) / duration + 0.5f));
    }

    case BB3_OUTPUT_VALUE_MODE_WAVEFORM: {
        float phase = state->waveformPhase0 + state->waveformTickCounter * state->waveformDphase;
        phase -= floorf(phase);
        state->waveformTickCounter++;

        float amplitude = (float)state->command.waveform.amplitude_dac;
        float offset = (float)state->command.waveform.offset_dac;
        float shape = bb3_waveform_shape(state->command.waveform.waveform, phase, state->command.waveform.dutyCycle);
        state->waveformShape = shape;

        return clamp_dac((int32_t)(offset + amplitude * shape / 2.0f + 0.5f));
    }

    case BB3_OUTPUT_VALUE_MODE_FIXED:
    default:
        return clamp_dac((int32_t)state->command.fixed.value_dac);
    }
}

uint16_t dac_compute_u_value(void) {
    return dac_compute_value(&g_uDacState);
}

uint16_t dac_compute_i_value(void) {
    return dac_compute_value(&g_iDacState);
}

////////////////////////////////////////////////////////////////////////////////
// Ramp and waveform of the power channel core transient modes (channel.h)

#include "channel.h"

static void apply_resource_command(uint8_t resource, const BB3_OutputValue *command) {
    if (resource == CH_RESOURCE_U) {
        dac_apply_u_command(command);
    } else {
        dac_apply_i_command(command);
    }
}

void hw_set_dac_ramp(uint8_t resource, float delay, float duration, uint16_t value) {
    BB3_OutputValue command;
    memset(&command, 0, sizeof(command));
    command.mode = BB3_OUTPUT_VALUE_MODE_RAMP;
    command.ramp.delay = delay;
    command.ramp.duration = duration;
    command.ramp.value_dac = value;
    apply_resource_command(resource, &command);
}

static uint32_t dac_code(float value) {
    if (value < 0) {
        return 0;
    }
    if (value > 0xFFFF) {
        return 0xFFFF;
    }
    return (uint32_t)(value + 0.5f);
}

void hw_set_dac_waveform(uint8_t resource, uint8_t waveform, float frequency, float phase_shift, float amplitude_dac, float offset_dac, float duty) {
    BB3_OutputValue command;
    memset(&command, 0, sizeof(command));
    command.mode = BB3_OUTPUT_VALUE_MODE_WAVEFORM;
    command.waveform.waveform = waveform;
    command.waveform.frequency = frequency;
    command.waveform.phaseShift = phase_shift;
    command.waveform.amplitude_dac = dac_code(amplitude_dac);
    command.waveform.offset_dac = dac_code(offset_dac);
    command.waveform.dutyCycle = duty;
    apply_resource_command(resource, &command);
}

bool hw_get_dac_waveform_shape(uint8_t resource, float *shape) {
    const DacChannelState *state = resource == CH_RESOURCE_U ? &g_uDacState : &g_iDacState;
    if (state->command.mode != BB3_OUTPUT_VALUE_MODE_WAVEFORM) {
        return false;
    }
    *shape = state->waveformShape;
    return true;
}
