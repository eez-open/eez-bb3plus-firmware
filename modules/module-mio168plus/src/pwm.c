/*
 * EEZ DIB MIO168+ firmware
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

#include <math.h>

#include "module.h"
#include "hw.h"
#include "pwm.h"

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
    double ticks = (double)APB1_TIMER_CLOCK / pwm_frequency;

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

    hw_pwm_tim4_write((uint16_t)(prescaler - 1), (uint16_t)(period - 1), pulse[0], pulse[1]);
}

static bool write_bias(void) {
    return hw_ioexp1_set_output(IOEXP1_BIAS_EN, bias_enabled && !inhibited);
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
    // the board initializes IOEXP1 with the bias off (din_init)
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

bb3_scpi_error_t pwm_set_state(uint8_t channel, bool enabled) {
    if (enabled && bias_enabled) {
        return BB3_SCPI_ERROR_SETTINGS_CONFLICT;
    }
    pwm_state[channel] = enabled;
    update();
    return 0;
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

bb3_scpi_error_t pwm_set_bias(bool enabled) {
    if (enabled && pwm_is_any_on()) {
        return BB3_SCPI_ERROR_SETTINGS_CONFLICT;
    }
    bias_enabled = enabled;
    return write_bias() ? 0 : BB3_SCPI_ERROR_HARDWARE_ERROR;
}

bool pwm_is_bias_enabled(void) {
    return bias_enabled;
}
