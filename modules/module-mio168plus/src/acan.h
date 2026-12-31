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

#ifndef ACAN_H
#define ACAN_H

////////////////////////////////////////////////////////////////////////////////
// acan.c - AC power analysis of one input pair, as in BB3 MIO168

#include "module.h"
#include "afe3/ain.h"

// input pairs, same values as the AcPair enum in the SCPI section of the
// project
#define ACAN_PAIR_P1 0 // AIN1 voltage, AIN2 current
#define ACAN_PAIR_P2 1 // AIN3 voltage, AIN4 current

typedef struct {
    // false until the first window is measured, also after an input of the pair
    // had no value
    bool valid;
    float voltage_rms;
    float current_rms;
    float active_power;   // W
    float reactive_power; // var
    float apparent_power; // VA
    float power_factor;
    // since enabled or reset
    float charge_ah;
    float energy_wh;
    float running_time; // s
} acan_results_t;

// Enabling, disabling or changing the pair resets the results.
void acan_set_enabled(bool enabled);
bool acan_is_enabled(void);
void acan_set_pair(uint8_t pair);
uint8_t acan_get_pair(void);
void acan_get_pair_channels(uint8_t pair, uint8_t *voltage_ain, uint8_t *current_ain);
// Resets the results, the charge, energy and running time.
void acan_reset(void);
// Called with each AIN sample: calibrated instantaneous values of all the
// inputs, NAN if not valid (range not set or switching).
void acan_on_sample(const float instant[AIN_NUM_CHANNELS]);
// The input has no value (ain_get_value): no results until the next window is
// measured, the charge, energy and running time go on then.
void acan_on_no_value(uint8_t ain);
// Returns false if the results are not valid yet.
bool acan_get_results(acan_results_t *results);

// efficiency formulas, same values as the AcEfficiencyFormula enum in the
// SCPI section of the project (and the field acan.efficiency_formula)
#define ACAN_EFFICIENCY_ACDC 0 // AC active power / DC power
#define ACAN_EFFICIENCY_DCAC 1 // DC power / AC active power

// The efficiency (%) of the analysed pair against the DC power of the other
// pair (the averaged values). Returns false if a value is not valid or the
// denominator is 0.
bool acan_get_efficiency(uint8_t formula, float *efficiency);

#endif // ACAN_H
