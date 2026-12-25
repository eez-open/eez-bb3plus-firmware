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

#ifndef PWM_H
#define PWM_H

////////////////////////////////////////////////////////////////////////////////
// pwm.c - the PWM outputs PWM1 .. PWM4 (DOUT4 .. DOUT7) and the clock output
// (DOUT6). PWM1, PWM2 and PWM3 share a timer, so they have the same frequency:
// setting it for one sets it for all three. PWM4 has its own.

#include "module.h"

#define PWM_MIN_FREQUENCY 0.1f
#define PWM_MAX_FREQUENCY 1000000.0f
#define PWM_DEFAULT_FREQUENCY 1000.0f
#define PWM_DEFAULT_DUTY 50.0f

// the output pin of a PWM channel and of the clock output, 0 - DOUT1
#define PWM_FIRST_PIN 3
#define CLOCK_OUTPUT_PIN 5

void pwm_init(void);
// *RST: off, the default frequency and duty; the clock output off
void pwm_reset(void);

// BB3_SCPI_ERROR_SETTINGS_CONFLICT if the pin is in use
bb3_scpi_error_t pwm_set_state(uint8_t channel, bool enabled);
bool pwm_get_state(uint8_t channel);

// PWM_MIN_FREQUENCY .. PWM_MAX_FREQUENCY
void pwm_set_frequency(uint8_t channel, float frequency);
float pwm_get_frequency(uint8_t channel);

// percent
void pwm_set_duty(uint8_t channel, float duty);
float pwm_get_duty(uint8_t channel);

// The clock output: the 10 MHz clock of BB3+ divided by a whole number, 3 to 15
// (3.33 MHz to 667 kHz). For a slower clock there is PWM3 on the same pin, with
// the duty 50 %.
#define CLOCK_OUTPUT_MIN_FREQUENCY ((float)HW_CLOCK_OUTPUT_SOURCE / HW_CLOCK_OUTPUT_MAX_DIVIDER)
#define CLOCK_OUTPUT_MAX_FREQUENCY ((float)HW_CLOCK_OUTPUT_SOURCE / HW_CLOCK_OUTPUT_MIN_DIVIDER)
#define CLOCK_OUTPUT_DEFAULT_DIVIDER 10

// BB3_SCPI_ERROR_SETTINGS_CONFLICT if the pin is in use,
// BB3_SCPI_ERROR_HARDWARE_ERROR without the clock of BB3+
bb3_scpi_error_t clock_output_set_state(bool enabled);
bool clock_output_get_state(void);
// takes the nearest frequency
void clock_output_set_frequency(float frequency);
float clock_output_get_frequency(void);

#endif // PWM_H
