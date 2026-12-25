/*
 * EEZ BB3+ module interface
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

// The readings of a module, kept for the sample streams, see bb3-readings.h.

#include "bb3-readings.h"

#include <string.h>

static int32_t *bb3_readings_values;
static bb3_readings_source_t *bb3_readings_sources;
static uint8_t bb3_readings_num_sources;

// The number of the kept readings is a power of 2, so the place of a reading
// stays the same when the number of the readings wraps around.
static uint32_t bb3_readings_kept;

// The number of the readings, and how many times it wrapped around. Written
// only by bb3_readings_push, after the values of the reading.
static volatile uint32_t bb3_readings_count;
static volatile uint32_t bb3_readings_count_wraps;

void bb3_readings_init(int32_t *values, uint32_t readings_kept, bb3_readings_source_t *sources, uint8_t num_sources) {
    uint32_t kept = 1;
    while (kept <= readings_kept / 2) {
        kept *= 2;
    }

    memset(sources, 0, num_sources * sizeof(sources[0]));

    bb3_readings_values = values;
    bb3_readings_sources = sources;
    bb3_readings_num_sources = num_sources;
    bb3_readings_kept = kept;
    bb3_readings_count = 0;
    bb3_readings_count_wraps = 0;
}

void bb3_readings_push(const int32_t *values) {
    uint32_t count = bb3_readings_count;
    memcpy(bb3_readings_values + (count & (bb3_readings_kept - 1)) * bb3_readings_num_sources, values, bb3_readings_num_sources * sizeof(values[0]));
    bb3_readings_count = count + 1;
    if (count + 1 == 0) {
        bb3_readings_count_wraps++;
    }
}

// The number of the readings without wrapping around: the conversions are
// compared by it, as one can stay for longer than the 32-bit number takes to
// wrap around. Read again if bb3_readings_push came in between.
static uint64_t bb3_readings_get_long_count(void) {
    uint32_t wraps;
    uint32_t count;
    do {
        wraps = bb3_readings_count_wraps;
        count = bb3_readings_count;
    } while (wraps != bb3_readings_count_wraps);
    return ((uint64_t)wraps << 32) | count;
}

static void bb3_readings_change_transform(uint8_t source, float offset, float scale, bool valid) {
    if (source >= bb3_readings_num_sources) {
        return;
    }
    bb3_readings_source_t *s = &bb3_readings_sources[source];
    uint64_t first = bb3_readings_get_long_count();
    if (first != s->current.first) {
        s->previous = s->current;
    }
    // changed again before a reading: no reading has the conversion it replaces
    s->current.first = first;
    s->current.offset = offset;
    s->current.scale = scale;
    s->current.valid = valid;
}

void bb3_readings_set_transform(uint8_t source, float offset, float scale) {
    bb3_readings_change_transform(source, offset, scale, true);
}

void bb3_readings_clear_transform(uint8_t source) {
    bb3_readings_change_transform(source, 0, 0, false);
}

uint32_t bb3_readings_taken(void) {
    return bb3_readings_count;
}

uint32_t bb3_readings_oldest(void) {
    return bb3_readings_count - bb3_readings_kept;
}

static bool bb3_readings_is_kept(uint32_t reading) {
    return bb3_readings_count - reading - 1 < bb3_readings_kept;
}

bool bb3_readings_get_raw(uint8_t source, uint32_t reading, int32_t *raw) {
    if (source >= bb3_readings_num_sources || !bb3_readings_is_kept(reading)) {
        return false;
    }
    *raw = bb3_readings_values[(reading & (bb3_readings_kept - 1)) * bb3_readings_num_sources + source];
    // not replaced by a newer reading meanwhile (bb3_readings_push in an
    // interrupt)
    return bb3_readings_is_kept(reading);
}

bool bb3_readings_get_transform(uint8_t source, uint32_t reading, float *offset, float *scale, uint32_t *end_reading, bool *has_end) {
    if (source >= bb3_readings_num_sources) {
        return false;
    }
    const bb3_readings_source_t *s = &bb3_readings_sources[source];

    // the reading is one of the last 2^32
    uint64_t count = bb3_readings_get_long_count();
    uint64_t long_reading = count - (uint32_t)((uint32_t)count - reading);

    const bb3_readings_transform_t *transform;
    if (long_reading >= s->current.first) {
        transform = &s->current;
        *has_end = false;
    } else if (long_reading >= s->previous.first) {
        transform = &s->previous;
        *end_reading = (uint32_t)s->current.first;
        *has_end = true;
    } else {
        // from before the previous conversion, which is not kept
        *end_reading = (uint32_t)s->previous.first;
        *has_end = true;
        return false;
    }

    if (!transform->valid) {
        if (!*has_end) {
            // the next reading can have a conversion
            *end_reading = (uint32_t)count;
            *has_end = true;
        }
        return false;
    }
    *offset = transform->offset;
    *scale = transform->scale;
    return true;
}
