#include <math.h>

#include "mio168.h"

// PWM1, PWM2 outputs on TIM4, see pwm_tim4.c. TIM4 is a 16-bit timer: the
// prescaler is the smallest one with which the period fits in 16 bits, so
// the duty resolution is as high as possible (at 1 MHz it is 90 steps).

static float pwm_frequency;
static float pwm_duty[PWM_NUM_CHANNELS];
static bool pwm_state[PWM_NUM_CHANNELS];

// bias outputs on the PWM pins (IOEXP1_BIAS_EN)
static bool bias_enabled;

// BB3+ inhibit (pwm_set_inhibited): the PWM and bias outputs off, the settings
// are kept
static bool inhibited;

static void update(void) {
    double ticks = PWM_TIMER_CLOCK / pwm_frequency;

    uint32_t prescaler = (uint32_t)ceil(ticks / 65536.0);
    if (prescaler < 1) {
        prescaler = 1;
    } else if (prescaler > 65536) {
        prescaler = 65536;
    }

    uint32_t period = (uint32_t)lround(ticks / prescaler);
    if (period < 2) {
        period = 2;
    } else if (period > 65536) {
        period = 65536;
    }

    uint32_t pulse[PWM_NUM_CHANNELS];
    for (int i = 0; i < PWM_NUM_CHANNELS; i++) {
        // pulse = period (ARR + 1) is always high
        pulse[i] = pwm_state[i] && !inhibited ? (uint32_t)lround(period * pwm_duty[i] / 100.0) : 0;
    }

    pwm_tim4_write((uint16_t)(prescaler - 1), (uint16_t)(period - 1), pulse[0], pulse[1]);
}

static bool write_bias(void) {
    uint8_t outputs = ioexp1_get_outputs();
    uint8_t new_outputs = bias_enabled && !inhibited ? (uint8_t)(outputs | IOEXP1_BIAS_EN) : (uint8_t)(outputs & ~IOEXP1_BIAS_EN);
    return new_outputs == outputs || ioexp1_set_outputs(new_outputs);
}

static void set_defaults(void) {
    pwm_frequency = PWM_DEFAULT_FREQUENCY;
    for (int i = 0; i < PWM_NUM_CHANNELS; i++) {
        pwm_duty[i] = 50.0f;
        pwm_state[i] = false;
    }
    bias_enabled = false;
}

void pwm_init(void) {
    set_defaults();
    // IOEXP1 is initialized later, with the bias off (din_ioexp_init)
    update();
}

bool pwm_reset(void) {
    set_defaults();
    update();
    return write_bias();
}

void pwm_set_inhibited(bool on) {
    inhibited = on;
    update();
    write_bias();
}

void pwm_set_frequency(float frequency) {
    pwm_frequency = frequency;
    update();
}

float pwm_get_frequency(void) {
    return pwm_frequency;
}

void pwm_set_duty(uint8_t channel, float duty) {
    pwm_duty[channel] = duty;
    update();
}

float pwm_get_duty(uint8_t channel) {
    return pwm_duty[channel];
}

void pwm_set_state(uint8_t channel, bool enabled) {
    pwm_state[channel] = enabled;
    update();
}

bool pwm_get_state(uint8_t channel) {
    return pwm_state[channel];
}

bool pwm_is_any_on(void) {
    for (int i = 0; i < PWM_NUM_CHANNELS; i++) {
        if (pwm_state[i]) {
            return true;
        }
    }
    return false;
}

bool pwm_set_bias(bool enabled) {
    bias_enabled = enabled;
    return write_bias();
}

bool pwm_is_bias_enabled(void) {
    return bias_enabled;
}
