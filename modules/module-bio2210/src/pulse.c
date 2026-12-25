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

#include "pulse.h"

// A higher prescaler is tried if the period is then closer to a whole number, e.g.
// 100 Hz is 40 x 62500 cycles. Up to twice the lowest one, so that there are at least
// ~32000 steps for the duty cycle.
#define NUM_TRIES 32

void pulse_set_frequency(hw_pulse_t *pulse, float frequency) {
    double cycles = (double)HW_CLOCK / frequency;
    uint32_t lowest = (uint32_t)ceil(cycles / HW_PULSE_MAX_PERIOD);
    double error = INFINITY;
    for (uint32_t i = 0; i < NUM_TRIES && i <= lowest && error > 0 && lowest + i <= HW_PULSE_MAX_PRESCALER; i++) {
        uint32_t prescaler = lowest + i;
        double period = round(cycles / prescaler);
        double new_error = fabs(period * prescaler - cycles);
        if (new_error < error) {
            error = new_error;
            pulse->prescaler = prescaler;
            pulse->period = (uint32_t)period;
        }
    }
}

void pulse_set_duty(hw_pulse_t *pulse, float duty) {
    pulse->high = (uint32_t)lround((double)pulse->period * duty / 100.0);
}

uint32_t pulse_get_cycles(const hw_pulse_t *pulse) {
    return pulse->prescaler * pulse->period;
}
