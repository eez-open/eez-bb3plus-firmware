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
// streams.c - the sample streams of the inputs (the sampled module fields ain[] and din)
// for the YT graphs and data logging, see "Sample streams" in docs/module_firmware.md:
// all the readings of readings.c. How many there are per second depends on the analog
// inputs that are on (ain_get_readings_per_second). With the Fast ADC the digital inputs
// have no samples.

#include "module.h"

// Called by protocol_init, after ain_init.
void streams_init(void);
// The readings from the reading first on, not taken yet, have another rate.
void streams_change_rate(double readings_per_second, uint32_t first);

#endif // STREAMS_H
