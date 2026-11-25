/*
 * EEZ DIB DCP405+ firmware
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
// Sample streams of the sampled module fields: U and I of the power channel
// (u.mon, i.mon), the shared module implementation in
// modules/interface/bb3-module.c, see bb3-module.h and "Field
// sample streams" in docs/module_protocol.md.
//
// Each raw ADC reading (hw_mon_readings_taken) is one sample, i24 (i16 above
// 85.3 kSPS, 15.6 effective bits at 128 kSPS). The ADC rate is
// CH_MON_READING_RATE_DEFAULT unless a stream needs a faster one
// (streams_update_rate).

#include "module.h"

// All streams stopped (until BB3+ asks for them), at the current ADC rate
// (hw_mon_reading_rate). Called by protocol_init.
void streams_init(void);

#endif // STREAMS_H
