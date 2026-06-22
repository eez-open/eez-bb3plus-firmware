#include "dcp405.h"

#include <memory.h>
#include <math.h>

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// DAC

static const uint8_t DATA_BUFFER_A = 0B00010000;
static const uint8_t DATA_BUFFER_B = 0B00100100;

void set_voltage(uint16_t value) {
    uint8_t data[3];

    data[0] = DATA_BUFFER_B;
    data[1] = value >> 8;
    data[2] = value & 0xFF;

    HAL_GPIO_WritePin(DAC_CS_GPIO_Port, DAC_CS_Pin, GPIO_PIN_RESET);
    HAL_SPI_Transmit(&hspi3, data, sizeof(data) / sizeof(data[0]), SPI_TIMEOUT);
    HAL_GPIO_WritePin(DAC_CS_GPIO_Port, DAC_CS_Pin, GPIO_PIN_SET);

    global_vars.u_dac = value;
}

void set_current(uint16_t value) {
    uint8_t data[3];

    data[0] = DATA_BUFFER_A;
    data[1] = value >> 8;
    data[2] = value & 0xFF;

    HAL_GPIO_WritePin(DAC_CS_GPIO_Port, DAC_CS_Pin, GPIO_PIN_RESET);
    HAL_SPI_Transmit(&hspi3, data, sizeof(data) / sizeof(data[0]), SPI_TIMEOUT);
    HAL_GPIO_WritePin(DAC_CS_GPIO_Port, DAC_CS_Pin, GPIO_PIN_SET);

    global_vars.i_dac = value;
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// Waveform functions used by BB3P_OUTPUT_VALUE_MODE_WAVEFORM. These mirror BB3+'s
// function_generator.cpp (and MIO168's funcgen.cpp) exactly, so all three
// waveform engines produce the same shape for the same parameters.

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define M_PI_F ((float)M_PI)

typedef float (*WaveformFunction)(float);

static float dcf(float t) {
    (void)t;
    return 0.0f;
}

static float sineHalfRectifiedf(float t) {
    if (t < M_PI_F) {
        return 2.0f * sinf(t);
    }
    return 0.0f;
}

static float sineFullRectifiedf(float t) {
    return 2.0f * sinf(t / 2.0f);
}

static float trianglef(float t) {
    float a, b, c;
    if (t < M_PI_F / 2.0f) {
        a = 0.0f; b = 1.0f; c = 0.0f;
    } else if (t < 3.0f * M_PI_F / 2.0f) {
        a = 1.0f; b = -1.0f; c = M_PI_F / 2.0f;
    } else {
        a = -1.0f; b = 1.0f; c = 3.0f * M_PI_F / 2.0f;
    }
    return a + b * (t - c) / (M_PI_F / 2.0f);
}

static float squaref(float t) {
    return t < M_PI_F ? 1.0f : -1.0f;
}

static float g_pulseDutyCycle;

static float pulsef(float t) {
    return t < g_pulseDutyCycle * 2.0f * M_PI_F / 100.0f ? 1.0f : -1.0f;
}

static float sawtoothf(float t) {
    return -1.0f + t / M_PI_F;
}

static float arbitraryf(float t) {
    (void)t;
    return 0.0f;
}

static WaveformFunction get_waveform_function(uint32_t waveform, float dutyCycle) {
    switch (waveform) {
    case BB3P_WAVEFORM_DC: return dcf;
    case BB3P_WAVEFORM_SINE: return sinf;
    case BB3P_WAVEFORM_HALF_RECTIFIED: return sineHalfRectifiedf;
    case BB3P_WAVEFORM_FULL_RECTIFIED: return sineFullRectifiedf;
    case BB3P_WAVEFORM_TRIANGLE: return trianglef;
    case BB3P_WAVEFORM_SQUARE: return squaref;
    case BB3P_WAVEFORM_PULSE:
        g_pulseDutyCycle = dutyCycle;
        return pulsef;
    case BB3P_WAVEFORM_SAWTOOTH: return sawtoothf;
    default: return arbitraryf; // BB3P_WAVEFORM_NONE, BB3P_WAVEFORM_ARBITRARY
    }
}

static float normalize_phase(float phi) {
    return phi - floorf(phi / (2.0f * M_PI_F)) * (2.0f * M_PI_F);
}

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

#define DAC_TICK_PERIOD_SEC (200.0e-6f)

typedef struct {
    BB3P_OutputValue command; // last command applied from the master, for edge detection

    uint32_t rampElapsedTicks;

    WaveformFunction waveformFunc;
    float waveformPhi0;
    float waveformDphi;
    uint32_t waveformTickCounter;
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
static void dac_apply_command(DacChannelState *state, const BB3P_OutputValue *newCommand) {
    if (memcmp(&state->command, newCommand, sizeof(BB3P_OutputValue)) == 0) {
        return;
    }

    // Keep dac_tick() (TIM6 ISR) from reading a half-updated command while
    // we're in the middle of writing these fields.
    HAL_NVIC_DisableIRQ(TIM6_IRQn);

    state->command = *newCommand;

    if (newCommand->mode == BB3P_OUTPUT_VALUE_MODE_RAMP) {
        state->rampElapsedTicks = 0;
    } else if (newCommand->mode == BB3P_OUTPUT_VALUE_MODE_WAVEFORM) {
        // DC is just a constant level. BB3+ folds it into this same formula
        // (offset_dac + amplitude_dac * waveformFunc(phi) / 2) by sending
        // waveform == BB3P_WAVEFORM_DC (which evaluates to a constant 0 here),
        // amplitude_dac == 0 and offset_dac == the DC level - see
        // Sync::setVoltageWaveform on the BB3+ side - so there's no separate
        // DC case needed here.
        state->waveformFunc = get_waveform_function(newCommand->waveform.waveform, newCommand->waveform.dutyCycle);
        state->waveformPhi0 = 2.0f * M_PI_F * newCommand->waveform.phaseShift / 360.0f;
        state->waveformDphi = 2.0f * M_PI_F * newCommand->waveform.frequency * DAC_TICK_PERIOD_SEC;
        state->waveformTickCounter = 0;
    }

    HAL_NVIC_EnableIRQ(TIM6_IRQn);
}

void dac_apply_u_command(const BB3P_OutputValue *command) {
    dac_apply_command(&g_uDacState, command);
}

void dac_apply_i_command(const BB3P_OutputValue *command) {
    dac_apply_command(&g_iDacState, command);
}

// Called every 250 us from dac_tick(). Advances the ramp/waveform (if any)
// by one tick and returns the DAC code it should now output.
static uint16_t dac_compute_value(DacChannelState *state) {
    switch (state->command.mode) {

    case BB3P_OUTPUT_VALUE_MODE_RAMP: {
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

    case BB3P_OUTPUT_VALUE_MODE_WAVEFORM: {
        float phi = normalize_phase(state->waveformPhi0 + state->waveformTickCounter * state->waveformDphi);
        state->waveformTickCounter++;

        float amplitude = (float)state->command.waveform.amplitude_dac;
        float offset = (float)state->command.waveform.offset_dac;
        float shape = state->waveformFunc ? state->waveformFunc(phi) : 0.0f;

        return clamp_dac((int32_t)(offset + amplitude * shape / 2.0f + 0.5f));
    }

    case BB3P_OUTPUT_VALUE_MODE_FIXED:
    default:
        return clamp_dac((int32_t)state->command.fixed.value_dac);
    }
}

// TIM6 period-elapsed callback (every 250 us, see HAL_TIM_PeriodElapsedCallback).
static void dac_tick(void) {
    uint16_t newUDac = dac_compute_value(&g_uDacState);
    uint16_t newIDac = dac_compute_value(&g_iDacState);

    if (newUDac == global_vars.u_dac && newIDac == global_vars.i_dac) {
        return;
    }

    SPI3_Init_For_DAC();

    if (newUDac != global_vars.u_dac) {
        set_voltage(newUDac);
    }
    if (newIDac != global_vars.i_dac) {
        set_current(newIDac);
    }
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim) {
    if (htim->Instance == TIM6) {
        dac_tick();
    }
}

void dac_init(void) {
    SPI3_Init_For_DAC();
    set_current(0);
    set_voltage(0);
}

// g_uDacState/g_iDacState start out zero-initialized (BB3P_OUTPUT_VALUE_MODE_FIXED,
// value_dac == 0), matching the set_voltage(0)/set_current(0) in dac_init(), so
// starting the timer won't cause a spurious first DAC write.
void dac_start(void) {
    HAL_TIM_Base_Start_IT(&htim6);
}
