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

#ifndef DIAG_H
#define DIAG_H

////////////////////////////////////////////////////////////////////////////////
// diag.c - the state of the parts of the module: what works and what doesn't, on
// the Diagnostics page (the fields diag) and as events of BB3+ when a part stops
// working.

#include "module.h"

// The parts. The order is the one of the Diagnostics page of the project: the
// fields diag.errors, diag.warnings and diag.not_checked have a bit for each.
typedef enum {
    DIAG_POWER,  // the power of the isolated side: the AC power of the module
    DIAG_IOEXP,  // the I/O expander PCAL9722
    DIAG_ADC,    // the ADC ADS131A04, U_mon and I_mon
    DIAG_SENSOR, // the temperature sensor TMP126
    DIAG_FUSE,   // the output fuse
    DIAG_EEPROM, // the EEPROM M24C32, the calibration
    DIAG_MCU,    // the supply of the MCU
    DIAG_CLOCK,  // the clock of the MCU
    DIAG_RESET,  // the reason of the last reset
    DIAG_NUM_ITEMS
} diag_item_t;

// Called by module_init, before the calibration is read from the EEPROM.
void diag_init(void);

// From the main loop: the state again, once per second.
void diag_tick(void);

// The write test of the EEPROM, which holds up the main loop for some 20 ms: not
// done while the output is on.
void diag_check(void);

#endif // DIAG_H
