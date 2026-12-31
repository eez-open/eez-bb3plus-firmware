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
#include <string.h>

#include "module.h"
#include "afe3/ain.h"
#include "acan.h"

////////////////////////////////////////////////////////////////////////////////
// AC power analysis of one input pair, as in BB3 MIO168 (acPowerCalc in
// dib-mio168-fw adc.cpp): RMS values, active, reactive and apparent power,
// power factor, charge and energy since enabled (or reset).
//
// Computed from each AIN sample (AIN_SAMPLE_RATE, calibrated instantaneous
// values) over windows of ACAN_WINDOW_SAMPLES, i.e. an integer number of
// periods at 50 Hz (30) and 60 Hz (36). Reactive power is the average of the
// voltage delayed by a quarter of the line period times the current.
// Samples taken while an input of the pair switches the range are skipped.

#define ACAN_WINDOW_SAMPLES 600

// voltage history for the quarter period delay, more than a quarter period
// at 50 Hz
#define VOLTAGE_HISTORY_SIZE 16

static struct {
    bool enabled;
    uint8_t pair;

    float voltage_history[VOLTAGE_HISTORY_SIZE];
    uint32_t voltage_history_index;
    uint32_t voltage_history_count;

    // current window
    double sum_vi;
    double sum_vdi;
    double sum_v2;
    double sum_i2;
    uint32_t window_samples; // all samples, also skipped
    uint32_t used_samples;   // samples in the sums

    // since enabled or reset
    double charge;   // As
    double energy;   // Ws
    uint32_t samples; // running time in samples

    acan_results_t results;
} acan;

static void reset_window(void) {
    acan.sum_vi = 0;
    acan.sum_vdi = 0;
    acan.sum_v2 = 0;
    acan.sum_i2 = 0;
    acan.window_samples = 0;
    acan.used_samples = 0;
}

void acan_reset(void) {
    reset_window();
    acan.voltage_history_count = 0;
    acan.voltage_history_index = 0;
    acan.charge = 0;
    acan.energy = 0;
    acan.samples = 0;
    acan.results.valid = false;
}

void acan_set_enabled(bool enabled) {
    if (enabled != acan.enabled) {
        acan.enabled = enabled;
        acan_reset();
    }
}

bool acan_is_enabled(void) {
    return acan.enabled;
}

void acan_set_pair(uint8_t pair) {
    if (pair != acan.pair) {
        acan.pair = pair;
        acan_reset();
    }
}

uint8_t acan_get_pair(void) {
    return acan.pair;
}

bool acan_get_efficiency(uint8_t formula, float *efficiency) {
    acan_results_t r;
    if (!acan_get_results(&r)) {
        return false;
    }

    // the DC power of the other pair
    uint8_t voltage_ain, current_ain;
    acan_get_pair_channels(acan_get_pair() == ACAN_PAIR_P1 ? ACAN_PAIR_P2 : ACAN_PAIR_P1, &voltage_ain, &current_ain);
    float dc_power = ain_get_value(voltage_ain) * ain_get_value(current_ain);

    float numerator = formula == ACAN_EFFICIENCY_ACDC ? r.active_power : dc_power;
    float denominator = formula == ACAN_EFFICIENCY_ACDC ? dc_power : r.active_power;
    if (isnan(numerator) || isnan(denominator) || denominator == 0) {
        return false;
    }
    *efficiency = numerator / denominator * 100.0f;
    return true;
}

void acan_get_pair_channels(uint8_t pair, uint8_t *voltage_ain, uint8_t *current_ain) {
    // AFE3+: AIN1, AIN3 voltage, AIN2, AIN4 current
    *voltage_ain = pair == ACAN_PAIR_P1 ? 0 : 2;
    *current_ain = pair == ACAN_PAIR_P1 ? 1 : 3;
}

void acan_on_no_value(uint8_t ain) {
    if (!acan.enabled) {
        return;
    }
    uint8_t voltage_ain, current_ain;
    acan_get_pair_channels(acan.pair, &voltage_ain, &current_ain);
    if (ain == voltage_ain || ain == current_ain) {
        reset_window();
        acan.voltage_history_count = 0;
        acan.results.valid = false;
    }
}

// voltage delayed by delay samples (fractional, linear interpolation)
static float get_delayed_voltage(float delay) {
    uint32_t whole = (uint32_t)delay;
    float fraction = delay - (float)whole;
    // index of the newest sample is voltage_history_index - 1
    uint32_t i0 = (acan.voltage_history_index + 2 * VOLTAGE_HISTORY_SIZE - 1 - whole) % VOLTAGE_HISTORY_SIZE;
    uint32_t i1 = (i0 + VOLTAGE_HISTORY_SIZE - 1) % VOLTAGE_HISTORY_SIZE;
    return acan.voltage_history[i0] * (1.0f - fraction) + acan.voltage_history[i1] * fraction;
}

void acan_on_sample(const float instant[AIN_NUM_CHANNELS]) {
    if (!acan.enabled) {
        return;
    }

    uint8_t voltage_ain, current_ain;
    acan_get_pair_channels(acan.pair, &voltage_ain, &current_ain);
    float v = instant[voltage_ain];
    float i = instant[current_ain];

    double dt = 1.0 / AIN_SAMPLE_RATE;
    acan.samples++;
    acan.window_samples++;

    if (!isnan(v) && !isnan(i)) {
        acan.voltage_history[acan.voltage_history_index] = v;
        acan.voltage_history_index = (acan.voltage_history_index + 1) % VOLTAGE_HISTORY_SIZE;
        if (acan.voltage_history_count < VOLTAGE_HISTORY_SIZE) {
            acan.voltage_history_count++;
        }

        float quarter_period = (float)AIN_SAMPLE_RATE / ain_get_line_frequency() / 4.0f;
        if (acan.voltage_history_count > (uint32_t)quarter_period + 1) {
            acan.sum_vi += (double)v * i;
            acan.sum_vdi += (double)get_delayed_voltage(quarter_period) * i;
            acan.sum_v2 += (double)v * v;
            acan.sum_i2 += (double)i * i;
            acan.used_samples++;

            acan.charge += i * dt;
            acan.energy += (double)v * i * dt;
        }
    } else {
        // the delay line restarts after the gap
        acan.voltage_history_count = 0;
    }

    if (acan.window_samples >= ACAN_WINDOW_SAMPLES) {
        // at least half of the window, otherwise the last results stay
        if (acan.used_samples >= ACAN_WINDOW_SAMPLES / 2) {
            acan_results_t *r = &acan.results;
            double n = acan.used_samples;
            r->voltage_rms = (float)sqrt(acan.sum_v2 / n);
            r->current_rms = (float)sqrt(acan.sum_i2 / n);
            r->active_power = (float)(acan.sum_vi / n);
            r->reactive_power = (float)(acan.sum_vdi / n);
            r->apparent_power = r->voltage_rms * r->current_rms;
            r->power_factor = r->apparent_power != 0 ? r->active_power / r->apparent_power : 0;
            r->valid = true;
        }
        reset_window();
    }
}

bool acan_get_results(acan_results_t *results) {
    *results = acan.results;
    results->charge_ah = (float)(acan.charge / 3600.0);
    results->energy_wh = (float)(acan.energy / 3600.0);
    results->running_time = (float)acan.samples / AIN_SAMPLE_RATE;
    return acan.results.valid;
}
