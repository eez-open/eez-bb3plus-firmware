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

#ifndef DIN_H
#define DIN_H

////////////////////////////////////////////////////////////////////////////////
// din.c - the digital inputs DIN1 .. DIN8. Each one can be turned off: then it is
// low for BB3+, whatever is on the pin. The UART (DIN1) and the SPI master (DIN2)
// get their pin also when it is off.

#include "module.h"

#define DIN_ALL ((1 << NUM_DIN) - 1)

void din_init(void);
// *RST: all on
void din_reset(void);

// the inputs that are on, bit 0 - DIN1
void din_set_enabled(uint8_t pins);
uint8_t din_get_enabled(void);

// The state of the inputs, the ones that are off 0.
uint8_t din_read(void);
// The same for the state read before (hw_din_read), also from an interrupt.
uint8_t din_mask(uint8_t state);

#endif // DIN_H
