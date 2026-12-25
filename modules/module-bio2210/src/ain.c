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
    // the average: the sum of the last count readings before next_reading, the
    // window is the count it goes to
    uint32_t window;
    uint32_t count;
    int32_t sum;
    int32_t last_raw;
    // V = raw * scale + offset, with the calibration
    float scale;
    float offset;
} input_t;

static input_t inputs[NUM_AIN];
static int32_t line_frequency = AIN_LINE_FREQUENCY_DEFAULT;

// the first reading that is not in the averages yet
static uint32_t next_reading;

////////////////////////////////////////////////////////////////////////////////
// The averages

// The average again from the readings that are kept
static void restart_average(uint8_t ain) {
    input_t *input = &inputs[ain];
    uint32_t kept = next_reading - bb3_readings_oldest();
    input->count = 0;
    input->sum = 0;
    for (uint32_t i = 1; i <= input->window && i <= kept; i++) {
        int32_t raw;
        if (!streams_get_ain_raw(ain, next_reading - i, &raw)) {
            break;
        }
        input->sum += raw;
        input->count++;
    }
}

static void add_reading(uint8_t ain) {
    input_t *input = &inputs[ain];
    int32_t raw;
    if (!streams_get_ain_raw(ain, next_reading, &raw)) {
        return;
    }
    input->last_raw = raw;
    input->sum += raw;
    if (input->count < input->window) {
        input->count++;
        return;
    }
    int32_t oldest;
    if (streams_get_ain_raw(ain, next_reading - input->window, &oldest)) {
        input->sum -= oldest;
    }
}

void ain_tick(void) {
    uint32_t taken = bb3_readings_taken();
    if (taken - next_reading > HW_ADC_READINGS_PER_SECOND) {
        // the main loop stood still, the averages start from the kept readings
        next_reading = taken;
        for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
            restart_average(ain);
        }
        return;
    }
    for (; next_reading != taken; next_reading++) {
        for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
            add_reading(ain);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

float ain_get_full_scale(uint8_t ain) {
    return ain < AIN_NUM_100V ? FULL_SCALE_100V : FULL_SCALE_10V;
}

float ain_get_value(uint8_t ain) {
    const input_t *input = &inputs[ain];
    if (input->count == 0) {
        return NAN;
    }
    return (float)input->sum / input->count * input->scale + input->offset;
}

bool ain_is_overflow(uint8_t ain) {
    return inputs[ain].last_raw >= HW_ADC_RAW_MAX;
}

static void update_window(uint8_t ain) {
    input_t *input = &inputs[ain];
    uint32_t window = (uint32_t)lroundf(input->nplc * HW_ADC_READINGS_PER_SECOND / line_frequency);
    input->window = window > 1 ? window : 1;
    restart_average(ain);
}

void ain_set_nplc(uint8_t ain, float nplc) {
    inputs[ain].nplc = nplc;
    update_window(ain);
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
        update_window(ain);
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
    streams_set_ain_transform(ain, input->offset, input->scale);
}

void ain_init(void) {
    next_reading = 0;
    line_frequency = AIN_LINE_FREQUENCY_DEFAULT;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        inputs[ain].last_raw = 0;
        ain_update(ain);
    }
    ain_reset();
}

void ain_reset(void) {
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        ain_set_nplc(ain, AIN_NPLC_DEFAULT);
    }
}
