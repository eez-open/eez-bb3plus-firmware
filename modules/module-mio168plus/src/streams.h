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

#ifndef STREAMS_H
#define STREAMS_H

////////////////////////////////////////////////////////////////////////////////
// Sample streams of the sampled module fields: AIN1 .. AIN4 (ain1 .. ain4) and
// the DIN pins (din, a bit field), see "Field sample streams" in
// docs/module_protocol.md. The shared module implementation is in
// modules/interface/bb3-module.c, see bb3-module.h.
//
// Each reading (readings.c) is one sample: the analog inputs i24 (i16 at 32
// and 64 kSPS, they have 16 bits), the DIN pins their state at the reading
// (read once per window, 1 ms of readings). The ADC rate follows the fastest
// analog input stream (streams_update_rate).

#include <stdint.h>

// All streams stopped (until BB3+ asks for them). Called by protocol_init.
void streams_init(void);


#endif // STREAMS_H
