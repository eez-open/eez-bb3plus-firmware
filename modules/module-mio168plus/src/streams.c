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

#include "module.h"
#include "hw.h"
#include "afe3/ain.h"
#include "readings.h"
#include "streams.h"


#include <math.h>

// the source of the readings with the DIN pins, after the analog inputs
// (the sources 0 to 3)
#define READING_DIN AIN_NUM_CHANNELS

static bb3_stream_state_t stream_states[NUM_STREAMS];

static const bb3_stream_def_t stream_defs[NUM_STREAMS] = {
    { MODULE_FIELD_AIN(0, MODULE_AIN_VALUE), BB3_STREAM_KIND_RAW, 0 },
    { MODULE_FIELD_AIN(1, MODULE_AIN_VALUE), BB3_STREAM_KIND_RAW, 1 },
    { MODULE_FIELD_AIN(2, MODULE_AIN_VALUE), BB3_STREAM_KIND_RAW, 2 },
    { MODULE_FIELD_AIN(3, MODULE_AIN_VALUE), BB3_STREAM_KIND_RAW, 3 },
    { MODULE_FIELD_DIN, BB3_STREAM_KIND_BITS, READING_DIN },
};

////////////////////////////////////////////////////////////////////////////////
// The readings: the ADC readings and the DIN pins, the callbacks of the
// runtime (bb3_streams_callbacks_t)

// the readings taken while the range switches and settles are not valid
// (readings_invalidate_begin)
static bool get_raw(uint8_t source, uint32_t seq, int32_t *raw) {
    if (source == READING_DIN) {
        uint8_t din;
        if (!readings_get_din_at(seq, &din)) {
            return false;
        }
        *raw = din;
        return true;
    }
    return readings_get(source, seq, raw);
}

////////////////////////////////////////////////////////////////////////////////
// ADC rate for the analog input streams


// a period at least this many readings at AIN_READINGS_PER_SECOND doesn't need
// a faster rate
#define MIN_READINGS 0.99f

// relative error of the period in the readings at the rate
static float period_error(float period, uint32_t rate) {
    float readings = floorf(period * rate + 0.5f);
    if (readings < 1) {
        readings = 1;
    }
    return fabsf(readings / rate - period) / period;
}

// AIN_READINGS_PER_SECOND (the best resolution) unless a stream asks for a
// period shorter than one reading at it, then 32 kSPS or
// AIN_MAX_READINGS_PER_SECOND, the one with the closer whole number of
// readings in the period (32 kSPS if the same).
static uint32_t get_needed_rate(float period) {
    if (!(period > 0) || period * AIN_READINGS_PER_SECOND >= MIN_READINGS) {
        return AIN_READINGS_PER_SECOND;
    }
    return period_error(period, AIN_MID_READINGS_PER_SECOND) <= period_error(period, AIN_MAX_READINGS_PER_SECOND) ? AIN_MID_READINGS_PER_SECOND : AIN_MAX_READINGS_PER_SECOND;
}


// After the FIELD_STREAM records of a frame: switches the ADC rate to the one
// the analog input streams need (16, 32 or 64 kSPS).
static void streams_update_rate(float min_raw_period) {
    uint32_t rate = get_needed_rate(min_raw_period);
    if (rate == readings_get_nominal_rate()) {
        return;
    }

    // the end only after a successful begin (see hw_adc_rate_switch_begin)
    uint32_t reading;
    if (!hw_adc_rate_switch_begin(rate, &reading)) {
        return;
    }
    readings_on_rate_change(rate, reading);
    bb3_streams_change_rate(readings_get_measured_rate(), reading, hw_adc_get_raw_format(rate));
    hw_adc_rate_switch_end();

    // the windows before the change, at the old rate, before another change
    // can come (e.g. from the other link in the same main loop pass)
    readings_tick();
}

static uint32_t get_sync_position(float *fraction) {
    *fraction = hw_adc_get_conversion_fraction();
    return hw_adc_get_conversion_count();
}

////////////////////////////////////////////////////////////////////////////////

static const bb3_streams_callbacks_t callbacks = {
    .get_readings_taken = readings_taken,
    .get_oldest_reading = readings_oldest,
    .get_raw = get_raw,
    .get_transform = ain_get_transform,
    .on_streams_changed = streams_update_rate,
    .get_sync_position = get_sync_position,
};

void streams_init(void) {
    bb3_streams_init(stream_states, stream_defs, NUM_STREAMS, &callbacks, AIN_READINGS_PER_SECOND, ADC_RAW_BITS, BB3_SAMPLE_FORMAT_INT24);
}
