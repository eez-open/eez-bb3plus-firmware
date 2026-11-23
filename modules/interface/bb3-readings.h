/*
 * EEZ BB3+ Application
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

// The readings of a module, kept for the sample streams (bb3-readings.c). It
// is optional: a module that doesn't keep its readings itself pushes each one
// here, and gives these functions to the runtime as its
// bb3_streams_callbacks_t:
//
//   static const bb3_streams_callbacks_t callbacks = {
//       .get_readings_taken = bb3_readings_taken,
//       .get_oldest_reading = bb3_readings_oldest,
//       .get_raw = bb3_readings_get_raw,
//       .get_transform = bb3_readings_get_transform,
//   };
//
// A reading has one value for each source (bb3_stream_def_t): the ADC
// channels, and the digital input pins as one value. The readings are
// numbered 0, 1, 2 and so on, in the order they are pushed.
//
// A module has one set of readings. bb3_readings_push can be called from an
// interrupt (the one that takes the readings), all the other functions from
// the main loop.

#ifndef BB3_READINGS_H
#define BB3_READINGS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The conversion of the raw values of a source, from the reading first on
// (counted without wrapping around). The fields are private.
typedef struct {
    uint64_t first;
    float offset;
    float scale;
    bool valid;
} bb3_readings_transform_t;

// The conversions of a source: the one of the new readings and the one before
// it (provide an array of num_sources to bb3_readings_init). The fields are
// private.
typedef struct {
    bb3_readings_transform_t current;
    bb3_readings_transform_t previous;
} bb3_readings_source_t;

// Called before bb3_streams_init. values is a caller-owned array of
// readings_kept * num_sources entries, sources one of num_sources entries.
// readings_kept is a power of 2 (a smaller one is taken if it is not): the
// readings of a few milliseconds more than the longest time between two
// frames.
void bb3_readings_init(int32_t *values, uint32_t readings_kept, bb3_readings_source_t *sources, uint8_t num_sources);

// One reading: values has the value of each source, by the source number.
// A BB3_STREAM_KIND_RAW source has the signed ADC value, of the raw_bits of
// bb3_streams_init. A BB3_STREAM_KIND_BITS source has the pin states.
void bb3_readings_push(const int32_t *values);

// value = offset + scale * raw for the source, for the readings pushed from
// now on. The readings pushed before keep the conversion they had. Call it
// when the conversion changes, e.g. at a range switch or after a calibration.
// A raw source sends no samples before the first call.
//
// The readings keep the last two conversions of a source: the readings from
// before the previous call that are not sent yet are lost.
void bb3_readings_set_transform(uint8_t source, float offset, float scale);

// The readings of the source pushed from now on are not valid (BB3+ sees them
// as lost samples), until the next bb3_readings_set_transform: e.g. while a
// range settles.
void bb3_readings_clear_transform(uint8_t source);

// The functions of bb3_streams_callbacks_t. bb3_readings_taken is safe in an
// interrupt, so the default sync position works (get_sync_position NULL).
uint32_t bb3_readings_taken(void);
uint32_t bb3_readings_oldest(void);
bool bb3_readings_get_raw(uint8_t source, uint32_t reading, int32_t *raw);
bool bb3_readings_get_transform(uint8_t source, uint32_t reading, float *offset, float *scale, uint32_t *end_reading, bool *has_end);

#ifdef __cplusplus
}
#endif

#endif // BB3_READINGS_H
