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

#ifndef READINGS_H
#define READINGS_H

////////////////////////////////////////////////////////////////////////////////
// readings.c - the readings of the inputs, kept for their averages (ain.c) and for the
// sample streams (streams.c). A reading is one conversion of each analog input that is
// on, and the digital inputs. With the Fast ADC it is only a conversion of one analog
// input, and the DMA puts it in the memory.
//
// The readings are numbered 0, 1, 2 and so on, the number wraps around. All the inputs
// that are kept have an equal part of the memory: the fewer there are, the longer the
// readings stay.

#include "module.h"

// the values that fit in the memory, 128 KB; a power of 2
#define READINGS_MEMORY_SIZE 65536U

// The sources of the readings: the analog inputs, then the digital input pins
#define READINGS_SOURCE_DIN NUM_AIN
#define READINGS_NUM_SOURCES (NUM_AIN + 1)

void readings_init(void);

// The next readings have these analog inputs (bit 0 - AIN1), with the digital inputs or
// not. The ones before are not kept. raw_shift: a raw value (hw.h) is the one in the
// memory shifted left by so many bits.
void readings_start(uint8_t inputs, bool with_din, uint8_t raw_shift);

// One reading, the values of the inputs that are not kept are ignored. Called from the
// ADC interrupt (or by the simulator).
void readings_put(const uint16_t ain[NUM_AIN], uint8_t din);

// For the DMA, only with one source: the reading n after readings_start (from 0) goes to
// n % READINGS_MEMORY_SIZE. readings_set_taken from the main loop says how many readings
// there are, as the number of the next one.
uint16_t *readings_get_memory(void);
void readings_set_taken(uint32_t taken);

// From the main loop, at least once per 2^32 readings.
void readings_tick(void);

// The number of the next reading and of the oldest one that is kept.
uint32_t readings_get_taken(void);
uint32_t readings_get_oldest(void);

// Each returns false if the reading is not kept or doesn't have the source.
bool readings_get_raw(uint8_t source, uint32_t reading, int32_t *raw);
// The sum of count readings of an analog input from first on, and the highest one.
bool readings_get_sum(uint8_t ain, uint32_t first, uint32_t count, int32_t *sum, int32_t *max);

// value = offset + scale * raw for the readings of the analog input from now on
void readings_set_transform(uint8_t ain, float offset, float scale);
// The input is off: the readings from now on have no value.
void readings_clear_transform(uint8_t ain);
// get_transform of bb3_streams_callbacks_t. The last two transforms of an input are kept.
bool readings_get_transform(uint8_t ain, uint32_t reading, float *offset, float *scale, uint32_t *end_reading, bool *has_end);

#endif // READINGS_H
