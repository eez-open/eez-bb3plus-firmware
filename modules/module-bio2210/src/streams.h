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

#ifndef STREAMS_H
#define STREAMS_H

////////////////////////////////////////////////////////////////////////////////
// streams.c - the readings of the inputs, and their sample streams (the sampled
// module fields ain[] and din) for the YT graphs and data logging, see "Sample
// streams" in docs/module_firmware.md. bb3-readings.h keeps the readings, ain.c
// averages them for the pages. How many there are per second depends on the analog
// inputs that are on (ain_get_readings_per_second).

#include "module.h"

// Before the readings start and before ain_init.
void streams_init_readings(void);
// Called by protocol_init, after ain_init.
void streams_init(void);
// The readings from the reading first on, not taken yet, have another rate.
void streams_change_rate(double readings_per_second, uint32_t first);

// One reading: a conversion of each analog input that is on (0 of the others) and the
// digital inputs. Called from the ADC interrupt (or by the simulator).
void streams_on_reading(const uint16_t ain[NUM_AIN], uint8_t din);

// value = offset + scale * raw for the readings of the analog input from now on
void streams_set_ain_transform(uint8_t ain, float offset, float scale);
// The input is off, from now on its stream has no samples.
void streams_clear_ain_transform(uint8_t ain);
// The raw value of the analog input, false if the reading is not kept (anymore).
bool streams_get_ain_raw(uint8_t ain, uint32_t reading, int32_t *raw);

#endif // STREAMS_H
