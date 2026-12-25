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

#include <math.h>

#include "module.h"
#include "hw.h"
#include "pins.h"
#include "pwm.h"

////////////////////////////////////////////////////////////////////////////////
// PWM. TIM1 (PWM1, PWM2, PWM3) is a 16-bit timer: the prescaler is the smallest
// one with which the period fits in 16 bits, so the duty resolution is as high
// as possible (at 1 MHz it is 250 steps). TIM5 (PWM4) has 32 bits, it needs no
// prescaler.

// the channels on TIM1, then the one on TIM5
#define TIMER5_CHANNEL HW_PWM_TIMER1_NUM_CHANNELS

static float timer1_frequency;
static float timer5_frequency;
static float duties[NUM_PWM];
static bool states[NUM_PWM];

static uint32_t get_pulse(uint8_t channel, uint32_t period) {
    // pulse = period is always high
    return states[channel] ? (uint32_t)llround((double)period * duties[channel] / 100.0) : 0;
}

static void update_timer1(void) {
    double ticks = (double)HW_PWM_CLOCK / timer1_frequency;
    uint32_t prescaler = (uint32_t)ceil(ticks / HW_PWM_TIMER1_MAX_PERIOD);
    uint32_t period = (uint32_t)lround(ticks / prescaler);

    uint32_t pulse[HW_PWM_TIMER1_NUM_CHANNELS];
    for (uint8_t channel = 0; channel < HW_PWM_TIMER1_NUM_CHANNELS; channel++) {
        pulse[channel] = get_pulse(channel, period);
    }
    hw_pwm_timer1_write(prescaler, period, pulse);
}

static void update_timer5(void) {
    uint32_t period = (uint32_t)llround((double)HW_PWM_CLOCK / timer5_frequency);
    hw_pwm_timer5_write(period, get_pulse(TIMER5_CHANNEL, period));
}

static void update(uint8_t channel) {
    if (channel < HW_PWM_TIMER1_NUM_CHANNELS) {
        update_timer1();
    } else {
        update_timer5();
    }
}

// The clock output, see below
static bool clock_enabled;
static uint8_t clock_divider;

void pwm_init(void) {
    timer1_frequency = PWM_DEFAULT_FREQUENCY;
    timer5_frequency = PWM_DEFAULT_FREQUENCY;
    for (uint8_t channel = 0; channel < NUM_PWM; channel++) {
        duties[channel] = PWM_DEFAULT_DUTY;
        states[channel] = false;
    }
    update_timer1();
    update_timer5();

    clock_enabled = false;
    clock_divider = CLOCK_OUTPUT_DEFAULT_DIVIDER;
    hw_clock_output_write(0);
}

void pwm_reset(void) {
    for (uint8_t channel = 0; channel < NUM_PWM; channel++) {
        pwm_set_state(channel, false);
    }
    clock_output_set_state(false);
    pwm_init();
}

bb3_scpi_error_t pwm_set_state(uint8_t channel, bool enabled) {
    uint8_t pin = PWM_FIRST_PIN + channel;
    if (enabled) {
        bb3_scpi_error_t error = pins_take(pin, PIN_USER_PWM);
        if (error) {
            return error;
        }
    } else {
        pins_release(pin, PIN_USER_PWM);
    }
    states[channel] = enabled;
    update(channel);
    return 0;
}

bool pwm_get_state(uint8_t channel) {
    return states[channel];
}

void pwm_set_frequency(uint8_t channel, float frequency) {
    if (channel < HW_PWM_TIMER1_NUM_CHANNELS) {
        timer1_frequency = frequency;
    } else {
        timer5_frequency = frequency;
    }
    update(channel);
}

float pwm_get_frequency(uint8_t channel) {
    return channel < HW_PWM_TIMER1_NUM_CHANNELS ? timer1_frequency : timer5_frequency;
}

void pwm_set_duty(uint8_t channel, float duty) {
    duties[channel] = duty;
    update(channel);
}

float pwm_get_duty(uint8_t channel) {
    return duties[channel];
}

////////////////////////////////////////////////////////////////////////////////
// The clock output

bb3_scpi_error_t clock_output_set_state(bool enabled) {
    if (enabled) {
        hw_diag_t diag;
        hw_get_diag(&diag);
        if (!diag.external_clock) {
            return BB3_SCPI_ERROR_HARDWARE_ERROR;
        }
        bb3_scpi_error_t error = pins_take(CLOCK_OUTPUT_PIN, PIN_USER_CLOCK);
        if (error) {
            return error;
        }
    } else {
        pins_release(CLOCK_OUTPUT_PIN, PIN_USER_CLOCK);
    }
    clock_enabled = enabled;
    hw_clock_output_write(enabled ? clock_divider : 0);
    return 0;
}

bool clock_output_get_state(void) {
    return clock_enabled;
}

static float get_clock_frequency(uint32_t divider) {
    return (float)HW_CLOCK_OUTPUT_SOURCE / divider;
}

void clock_output_set_frequency(float frequency) {
    uint32_t nearest = HW_CLOCK_OUTPUT_MIN_DIVIDER;
    for (uint32_t divider = nearest + 1; divider <= HW_CLOCK_OUTPUT_MAX_DIVIDER; divider++) {
        if (fabsf(get_clock_frequency(divider) - frequency) < fabsf(get_clock_frequency(nearest) - frequency)) {
            nearest = divider;
        }
    }
    clock_divider = (uint8_t)nearest;
    if (clock_enabled) {
        hw_clock_output_write(clock_divider);
    }
}

float clock_output_get_frequency(void) {
    return get_clock_frequency(clock_divider);
}
