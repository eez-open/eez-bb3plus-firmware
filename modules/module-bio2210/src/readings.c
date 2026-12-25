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

#include <string.h>

#include "readings.h"

static uint16_t memory[READINGS_MEMORY_SIZE];

#define NO_COLUMN 0xFF

// How the readings are in the memory: capacity (a power of 2) rows of row_size values.
// The reading origin is in the row 0.
static uint8_t columns[READINGS_NUM_SOURCES];
static uint8_t row_size;
static uint8_t shift;
static uint32_t capacity;
static uint32_t origin;

// written by the interrupt (readings_put) or in the main loop (readings_set_taken)
static volatile uint32_t num_taken;
static volatile uint32_t num_kept;

// The oldest rows are not used, the next readings are put there while the main loop reads
// the memory: 4 ms at 500000 readings per second.
static uint32_t get_max_kept(void) {
    return capacity - capacity / 32;
}

static uint32_t get_row(uint32_t reading) {
    return (reading - origin) & (capacity - 1);
}

static bool is_kept(uint32_t reading) {
    return num_taken - reading - 1 < num_kept;
}

////////////////////////////////////////////////////////////////////////////////
// The transforms

typedef struct {
    // the first reading that has it, counted without wrapping around
    uint64_t first;
    float offset;
    float scale;
    bool valid;
} transform_t;

static struct {
    transform_t current;
    transform_t previous;
} transforms[NUM_AIN];

// The number of the next reading without wrapping around: a transform can stay for longer
// than the 32-bit number takes to wrap around.
static uint64_t long_taken;

static uint64_t get_long_taken(void) {
    long_taken += (uint32_t)(num_taken - (uint32_t)long_taken);
    return long_taken;
}

void readings_tick(void) {
    get_long_taken();
}

static void change_transform(uint8_t ain, float offset, float scale, bool valid) {
    uint64_t first = get_long_taken();
    if (first != transforms[ain].current.first) {
        transforms[ain].previous = transforms[ain].current;
    }
    // changed again before a reading: no reading has the transform it replaces
    transforms[ain].current = (transform_t){ .first = first, .offset = offset, .scale = scale, .valid = valid };
}

void readings_set_transform(uint8_t ain, float offset, float scale) {
    change_transform(ain, offset, scale, true);
}

void readings_clear_transform(uint8_t ain) {
    change_transform(ain, 0, 0, false);
}

bool readings_get_transform(uint8_t ain, uint32_t reading, float *offset, float *scale, uint32_t *end_reading, bool *has_end) {
    // the reading is one of the last 2^32
    uint64_t taken = get_long_taken();
    uint64_t long_reading = taken - (uint32_t)((uint32_t)taken - reading);

    const transform_t *current = &transforms[ain].current;
    const transform_t *previous = &transforms[ain].previous;
    if (long_reading < previous->first) {
        *end_reading = (uint32_t)previous->first;
        *has_end = true;
        return false;
    }

    const transform_t *transform = long_reading < current->first ? previous : current;
    *end_reading = (uint32_t)current->first;
    *has_end = transform == previous;
    if (!transform->valid) {
        if (!*has_end) {
            // the next reading can have one
            *end_reading = (uint32_t)taken;
            *has_end = true;
        }
        return false;
    }
    *offset = transform->offset;
    *scale = transform->scale;
    return true;
}

////////////////////////////////////////////////////////////////////////////////

void readings_init(void) {
    num_taken = 0;
    long_taken = 0;
    memset(transforms, 0, sizeof(transforms));
    readings_start(0, true, 0);
}

void readings_start(uint8_t inputs, bool with_din, uint8_t raw_shift) {
    row_size = 0;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        columns[ain] = (inputs >> ain) & 1 ? row_size++ : NO_COLUMN;
    }
    columns[READINGS_SOURCE_DIN] = with_din ? row_size++ : NO_COLUMN;

    capacity = READINGS_MEMORY_SIZE;
    while (capacity * row_size > READINGS_MEMORY_SIZE) {
        capacity /= 2;
    }
    shift = raw_shift;
    origin = num_taken;
    num_kept = 0;
}

void readings_put(const uint16_t ain[NUM_AIN], uint8_t din) {
    uint16_t *row = memory + get_row(num_taken) * row_size;
    for (uint8_t i = 0; i < NUM_AIN; i++) {
        if (columns[i] != NO_COLUMN) {
            row[columns[i]] = ain[i];
        }
    }
    if (columns[READINGS_SOURCE_DIN] != NO_COLUMN) {
        row[columns[READINGS_SOURCE_DIN]] = din;
    }

    num_taken = num_taken + 1;
    if (num_kept < get_max_kept()) {
        num_kept = num_kept + 1;
    }
}

uint16_t *readings_get_memory(void) {
    return memory;
}

void readings_set_taken(uint32_t taken) {
    uint32_t kept = num_kept + (taken - num_taken);
    num_kept = kept < get_max_kept() ? kept : get_max_kept();
    num_taken = taken;
}

uint32_t readings_get_taken(void) {
    return num_taken;
}

uint32_t readings_get_oldest(void) {
    return num_taken - num_kept;
}

bool readings_get_raw(uint8_t source, uint32_t reading, int32_t *raw) {
    uint8_t column = columns[source];
    if (column == NO_COLUMN || !is_kept(reading)) {
        return false;
    }
    uint16_t value = memory[get_row(reading) * row_size + column];
    *raw = source == READINGS_SOURCE_DIN ? value : value << shift;
    return true;
}

bool readings_get_sum(uint8_t ain, uint32_t first, uint32_t count, int32_t *sum, int32_t *max) {
    if (columns[ain] == NO_COLUMN || !is_kept(first) || !is_kept(first + count - 1)) {
        return false;
    }
    int32_t s = 0;
    int32_t m = 0;
    uint32_t row = get_row(first);
    for (uint32_t i = 0; i < count; i++) {
        int32_t value = memory[row * row_size + columns[ain]];
        s += value;
        if (value > m) {
            m = value;
        }
        row = (row + 1) & (capacity - 1);
    }
    *sum = s << shift;
    *max = m << shift;
    return true;
}
