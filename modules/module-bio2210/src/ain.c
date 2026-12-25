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

#include <bb3-readings.h>

#include "module.h"
#include "hw.h"
#include "ain.h"
#include "cal.h"
#include "streams.h"

// The input voltage of HW_ADC_FULL_SCALE: the reference voltage of the MCU
// (2.495 V) with the input dividers (41.964 and 4.1646)
#define FULL_SCALE_100V 104.70f
#define FULL_SCALE_10V 10.391f

typedef struct {
    float nplc;
    // the average: the sum of the last count readings, the window is the count it
    // goes to
    uint32_t window;
    uint32_t count;
    int32_t sum;
    int32_t last_raw;
    // the value until the first reading after the inputs changed
    float held_value;
    // V = raw * scale + offset, with the calibration
    float scale;
    float offset;
    // its part of history
    uint16_t *history;
} input_t;

static input_t inputs[NUM_AIN];
static int32_t line_frequency = AIN_LINE_FREQUENCY_DEFAULT;

// the inputs that are on, bit 0 - AIN1, and how often each is read
static uint8_t enabled;
static double readings_per_second;

// the first reading that is not in the averages yet
static uint32_t next_reading;

////////////////////////////////////////////////////////////////////////////////
// The averages

// The readings of the longest average, 25 periods of 50 Hz. The inputs that are on
// have an equal part each: with more of them each has fewer readings.
#define HISTORY_SIZE 16000U
_Static_assert(HISTORY_SIZE >= (uint32_t)AIN_NPLC_MAX * HW_ADC_MAX_READINGS_PER_SECOND / 50, "HISTORY_SIZE");
_Static_assert(HISTORY_SIZE / NUM_AIN >= (uint32_t)AIN_NPLC_MAX * HW_ADC_SCAN_RATE / 2 / 50, "HISTORY_SIZE");

static uint16_t history[HISTORY_SIZE];
// of one input: the size, the place of the next reading and the number of readings
static uint32_t history_size;
static uint32_t history_next;
static uint32_t history_count;

static bool is_enabled(uint8_t ain) {
    return (enabled >> ain) & 1;
}

// the reading n before the next one, 1 is the last one
static uint16_t get_history(const input_t *input, uint32_t n) {
    return input->history[history_next >= n ? history_next - n : history_next + history_size - n];
}

// The average again from the readings that are kept
static void restart_average(input_t *input) {
    input->count = input->window < history_count ? input->window : history_count;
    input->sum = 0;
    for (uint32_t n = 1; n <= input->count; n++) {
        input->sum += get_history(input, n);
    }
}

static void clear_history(void) {
    history_next = 0;
    history_count = 0;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        inputs[ain].count = 0;
        inputs[ain].sum = 0;
    }
}

static void add_reading(uint8_t ain) {
    input_t *input = &inputs[ain];
    int32_t raw;
    if (streams_get_ain_raw(ain, next_reading, &raw)) {
        input->last_raw = raw;
    }
    if (input->count == input->window) {
        input->sum -= get_history(input, input->window);
    } else {
        input->count++;
    }
    input->sum += input->last_raw;
    input->history[history_next] = (uint16_t)input->last_raw;
}

void ain_tick(void) {
    uint32_t taken = bb3_readings_taken();
    uint32_t kept = taken - bb3_readings_oldest();
    if (taken - next_reading > kept * 3 / 4) {
        // the main loop stood still, the averages start again
        next_reading = taken - kept / 4;
        clear_history();
    }
    for (; next_reading != taken; next_reading++) {
        for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
            if (is_enabled(ain)) {
                add_reading(ain);
            }
        }
        if (++history_next == history_size) {
            history_next = 0;
        }
        if (history_count < history_size) {
            history_count++;
        }
    }
}

static void update_window(input_t *input) {
    uint32_t window = (uint32_t)lround(input->nplc * readings_per_second / line_frequency);
    if (window < 1) {
        window = 1;
    }
    input->window = window < history_size ? window : history_size;
}

////////////////////////////////////////////////////////////////////////////////

// The inputs from the reading first on
static void set_inputs(uint8_t new_enabled, uint32_t first) {
    uint8_t changed = enabled ^ new_enabled;
    uint8_t num_enabled = 0;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        // NAN if it was off
        inputs[ain].held_value = ain_get_value(ain);
        num_enabled += (new_enabled >> ain) & 1;
    }

    enabled = new_enabled;
    readings_per_second = num_enabled > 1 ? (double)HW_ADC_SCAN_RATE / num_enabled : HW_ADC_MAX_READINGS_PER_SECOND;
    next_reading = first;
    history_size = HISTORY_SIZE / (num_enabled > 1 ? num_enabled : 1);
    clear_history();

    uint16_t *next_history = history;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        input_t *input = &inputs[ain];
        update_window(input);
        if (is_enabled(ain)) {
            input->history = next_history;
            next_history += history_size;
        } else {
            input->last_raw = 0;
        }
        if ((changed >> ain) & 1) {
            if (is_enabled(ain)) {
                streams_set_ain_transform(ain, input->offset, input->scale);
            } else {
                streams_clear_ain_transform(ain);
            }
        }
    }
}

void ain_set_enabled(uint8_t new_enabled) {
    if (new_enabled == enabled) {
        return;
    }
    uint32_t first = hw_adc_change_inputs_begin();
    set_inputs(new_enabled, first);
    streams_change_rate(readings_per_second, first);
    hw_adc_change_inputs_end(enabled);
}

uint8_t ain_get_enabled(void) {
    return enabled;
}

double ain_get_readings_per_second(void) {
    return readings_per_second;
}

////////////////////////////////////////////////////////////////////////////////

float ain_get_full_scale(uint8_t ain) {
    return ain < AIN_NUM_100V ? FULL_SCALE_100V : FULL_SCALE_10V;
}

float ain_get_value(uint8_t ain) {
    const input_t *input = &inputs[ain];
    if (!is_enabled(ain)) {
        return NAN;
    }
    if (input->count == 0) {
        return input->held_value;
    }
    return (float)input->sum / input->count * input->scale + input->offset;
}

bool ain_is_overflow(uint8_t ain) {
    return inputs[ain].last_raw >= HW_ADC_RAW_MAX;
}

void ain_set_nplc(uint8_t ain, float nplc) {
    inputs[ain].nplc = nplc;
    update_window(&inputs[ain]);
    restart_average(&inputs[ain]);
}

float ain_get_nplc(uint8_t ain) {
    return inputs[ain].nplc;
}

bool ain_set_line_frequency(int32_t frequency) {
    if (frequency != 50 && frequency != 60) {
        return false;
    }
    line_frequency = frequency;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        ain_set_nplc(ain, inputs[ain].nplc);
    }
    return true;
}

int32_t ain_get_line_frequency(void) {
    return line_frequency;
}

void ain_update(uint8_t ain) {
    input_t *input = &inputs[ain];
    float cal_scale, cal_offset;
    cal_ain_linear(ain, &cal_scale, &cal_offset);
    input->scale = ain_get_full_scale(ain) / HW_ADC_FULL_SCALE * cal_scale;
    input->offset = cal_offset;
    if (is_enabled(ain)) {
        streams_set_ain_transform(ain, input->offset, input->scale);
    }
}

void ain_init(void) {
    line_frequency = AIN_LINE_FREQUENCY_DEFAULT;
    enabled = 0;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        inputs[ain].nplc = AIN_NPLC_DEFAULT;
        inputs[ain].last_raw = 0;
        ain_update(ain);
    }
    set_inputs(AIN_ALL, 0);
}

void ain_reset(void) {
    ain_set_enabled(AIN_ALL);
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        ain_set_nplc(ain, AIN_NPLC_DEFAULT);
    }
}
