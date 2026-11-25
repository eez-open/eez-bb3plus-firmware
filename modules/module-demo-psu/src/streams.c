/*
 * EEZ BB3+ Demo PSU module
 *
 * MIT License
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#include "module.h"
#include "hw.h"

////////////////////////////////////////////////////////////////////////////////
// The sample streams, for the YT graphs and data logging. The runtime sends
// each reading as a sample, BB3+ averages them over the periods it needs.
// See "Sample streams" in docs/module_firmware.md.
//
// The hardware takes READINGS_PER_SECOND readings per second. One stream of
// each kind:
//
//   u.mon, i.mon  BB3_STREAM_KIND_RAW: the raw ADC reading with its transform
//                 (10000 samples per second)
//   din           BB3_STREAM_KIND_BITS: the digital input pins at the reading
//
// p.mon is not streamed. The YT graph draws the power as the product of u.mon
// and i.mon, and data logging computes it the same way.

// The sources of a reading: the ADC channels and the digital input pins, read
// with each reading
#define READING_U 0
#define READING_I 1
#define READING_DIN 2
#define NUM_SOURCES 3

static bb3_stream_state_t stream_states[DEMO_NUM_STREAMS];

static const bb3_stream_def_t stream_defs[DEMO_NUM_STREAMS] = {
    { MODULE_FIELD_U(MODULE_U_MON), BB3_STREAM_KIND_RAW, READING_U },
    { MODULE_FIELD_I(MODULE_I_MON), BB3_STREAM_KIND_RAW, READING_I },
    { MODULE_FIELD_DIN, BB3_STREAM_KIND_BITS, READING_DIN },
};

////////////////////////////////////////////////////////////////////////////////
// The readings. bb3-readings.h keeps them: the hardware gives each one to
// streams_on_reading, and the runtime reads them with the bb3_readings_...
// functions (the callbacks at the end of this file). The runtime sends the raw
// values with their conversion, and BB3+ converts them to volts and amperes.

// The readings kept: 1.6 seconds (a power of 2)
#define READINGS_KEPT 16384U

static int32_t reading_values[READINGS_KEPT * NUM_SOURCES];
static bb3_readings_source_t reading_sources[NUM_SOURCES];

static float full_scale(uint8_t source) {
    return source == READING_U ? U_FULL_SCALE : I_FULL_SCALE;
}

void streams_on_reading(int32_t u_raw, int32_t i_raw, uint8_t din) {
    int32_t values[NUM_SOURCES];
    values[READING_U] = u_raw;
    values[READING_I] = i_raw;
    values[READING_DIN] = din;
    bb3_readings_push(values);
}

////////////////////////////////////////////////////////////////////////////////
// The measured values for the pages, every millisecond. The streams don't use
// them, the runtime reads the readings itself.

#define MEASURE_READINGS (READINGS_PER_SECOND / 1000)

// the first reading of the next millisecond
static uint32_t measure_start;

// The average value of the channel in the millisecond
static float get_value(uint8_t channel) {
    int64_t sum = 0;
    for (uint32_t i = 0; i < MEASURE_READINGS; i++) {
        int32_t raw;
        if (bb3_readings_get_raw(channel, measure_start + i, &raw)) {
            sum += raw;
        }
    }
    return (float)sum / MEASURE_READINGS / RAW_MAX * full_scale(channel);
}

void streams_tick(void) {
    uint32_t taken = bb3_readings_taken();
    if (taken - measure_start < MEASURE_READINGS) {
        return;
    }
    // the newest whole millisecond
    measure_start = taken - MEASURE_READINGS;

    float u = get_value(READING_U);
    float i = get_value(READING_I);

    i = channel_get_i_mon(i);

    module_fields.u.mon = u;
    module_fields.i.mon = i;
    module_fields.p.mon = u * i;
    module_fields.din = hw_read_din();

    measure_start = taken;
}

////////////////////////////////////////////////////////////////////////////////

static const bb3_streams_callbacks_t callbacks = {
    .get_readings_taken = bb3_readings_taken,
    .get_oldest_reading = bb3_readings_oldest,
    .get_raw = bb3_readings_get_raw,
    .get_transform = bb3_readings_get_transform,
    .get_sync_position = hw_sync_position,
};

void streams_init(void) {
    bb3_readings_init(reading_values, READINGS_KEPT, reading_sources, NUM_SOURCES);

    // the conversion never changes, there is no range switching
    bb3_readings_set_transform(READING_U, 0, full_scale(READING_U) / RAW_MAX);
    bb3_readings_set_transform(READING_I, 0, full_scale(READING_I) / RAW_MAX);

    bb3_streams_init(stream_states, stream_defs, DEMO_NUM_STREAMS, &callbacks, READINGS_PER_SECOND, RAW_BITS, BB3_SAMPLE_FORMAT_INT24);
}
