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

#ifndef PULSE_H
#define PULSE_H

////////////////////////////////////////////////////////////////////////////////
// pulse.c - the pulses of the timers (hw_pulse_t) from a frequency and a duty cycle,
// for PWM (pwm.c) and for the function generator (funcgen.c)

#include "module.h"
#include "hw.h"

// Hz. The period is a whole number of the cycles of the timers, 4 ns: at 1 MHz a step is
// 0.4 % of the frequency and of the duty cycle, at 100 kHz 0.04 %.
#define PULSE_MIN_FREQUENCY 0.1f
#define PULSE_MAX_FREQUENCY 1000000.0f

// Sets the prescaler and the period. The same frequency always gets the same ones.
void pulse_set_frequency(hw_pulse_t *pulse, float frequency);
// percent, after the frequency
void pulse_set_duty(hw_pulse_t *pulse, float duty);
// the period in cycles of HW_CLOCK
uint32_t pulse_get_cycles(const hw_pulse_t *pulse);

#endif // PULSE_H
