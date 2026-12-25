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
#include "pulse.h"
#include "pwm.h"

static float frequencies[NUM_PWM];
static float duties[NUM_PWM];
static bool states[NUM_PWM];

static uint8_t get_pin(uint8_t channel) {
    return PWM_FIRST_PIN + channel;
}

static void update(uint8_t channel) {
    if (states[channel]) {
        hw_pulse_t pulse = { .start = 0 };
        pulse_set_frequency(&pulse, frequencies[channel]);
        pulse_set_duty(&pulse, duties[channel]);
        // the same time origin for all, so the ones with the same frequency start their
        // periods together
        hw_pulse_write(get_pin(channel), &pulse, 0);
    }
}

// The clock output, see below
static bool clock_enabled;
static uint8_t clock_divider;

void pwm_init(void) {
    for (uint8_t channel = 0; channel < NUM_PWM; channel++) {
        frequencies[channel] = PWM_DEFAULT_FREQUENCY;
        duties[channel] = PWM_DEFAULT_DUTY;
        states[channel] = false;
    }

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
    if (enabled == states[channel]) {
        return 0;
    }
    if (enabled) {
        bb3_scpi_error_t error = pins_take(get_pin(channel), PIN_USER_PWM);
        if (error) {
            return error;
        }
    } else {
        pins_release(get_pin(channel), PIN_USER_PWM);
        hw_pulse_stop(get_pin(channel));
    }
    states[channel] = enabled;
    update(channel);
    return 0;
}

bool pwm_get_state(uint8_t channel) {
    return states[channel];
}

void pwm_set_frequency(uint8_t channel, float frequency) {
    frequencies[channel] = frequency;
    update(channel);
}

float pwm_get_frequency(uint8_t channel) {
    return frequencies[channel];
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
