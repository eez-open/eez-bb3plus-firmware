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

#include "module.h"
#include "hw.h"
#include "ain.h"
#include "readings.h"
#include "streams.h"

#define AIN_STREAM(ain) { MODULE_FIELD_AIN(ain, MODULE_AIN_VALUE), BB3_STREAM_KIND_RAW, ain }

static const bb3_stream_def_t stream_defs[NUM_STREAMS] = {
    { MODULE_FIELD_DIN, BB3_STREAM_KIND_BITS, READINGS_SOURCE_DIN },
    AIN_STREAM(0),
    AIN_STREAM(1),
    AIN_STREAM(2),
    AIN_STREAM(3),
    AIN_STREAM(4),
    AIN_STREAM(5),
    AIN_STREAM(6),
    AIN_STREAM(7),
};

static bb3_stream_state_t stream_states[NUM_STREAMS];

#define RAW_FORMAT BB3_SAMPLE_FORMAT_INT16

static const bb3_streams_callbacks_t callbacks = {
    .get_readings_taken = readings_get_taken,
    .get_oldest_reading = readings_get_oldest,
    .get_raw = readings_get_raw,
    .get_transform = readings_get_transform,
    .get_sync_position = hw_adc_get_sync_position,
};

void streams_init(void) {
    bb3_streams_init(stream_states, stream_defs, NUM_STREAMS, &callbacks, ain_get_readings_per_second(), HW_ADC_RAW_BITS, RAW_FORMAT);
}

void streams_change_rate(double readings_per_second, uint32_t first) {
    bb3_streams_change_rate(readings_per_second, first, RAW_FORMAT);
}
