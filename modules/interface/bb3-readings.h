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
