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

#ifndef PWM_H
#define PWM_H

////////////////////////////////////////////////////////////////////////////////
// pwm.c - PWM1, PWM2 outputs

#include "module.h"

#define PWM_NUM_CHANNELS 2
// double, 0.1f is above 0.1
#define PWM_MIN_FREQUENCY 0.1
#define PWM_MAX_FREQUENCY 1000000.0
#define PWM_DEFAULT_FREQUENCY 1000.0f

// Both outputs off (low), PWM_DEFAULT_FREQUENCY, 50 % duty, bias off.
void pwm_init(void);
// *RST: the settings of pwm_init, returns false on SPI error (bias).
bool pwm_reset(void);
// BB3+ inhibit: the PWM and bias outputs off while inhibited, the settings are
// kept.
void pwm_set_inhibited(bool inhibited);

// The following functions don't check the arguments.

// Frequency of both outputs (TIM4 is shared).
void pwm_set_frequency(float frequency);
float pwm_get_frequency(void);
// Duty cycle in percent (0 .. 100).
void pwm_set_duty(uint8_t channel, float duty);
float pwm_get_duty(uint8_t channel);
// The bias outputs are on the PWM pins, so an output can't be on with the
// bias on, and the bias can't be on with an output on: the setters return
// BB3_SCPI_ERROR_SETTINGS_CONFLICT then, otherwise 0 or the SCPI error.
//
// Output off is low.
bb3_scpi_error_t pwm_set_state(uint8_t channel, bool enabled);
bool pwm_get_state(uint8_t channel);
bool pwm_is_any_on(void);
// Bias outputs, +15 V / -15 V on the PWM1 / PWM2 pins (IOEXP1_BIAS_EN),
// BB3_SCPI_ERROR_HARDWARE_ERROR on SPI error.
bb3_scpi_error_t pwm_set_bias(bool enabled);
bool pwm_is_bias_enabled(void);

#endif // PWM_H
