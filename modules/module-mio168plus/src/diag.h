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

#ifndef DIAG_H
#define DIAG_H

////////////////////////////////////////////////////////////////////////////////
// diag.c - the state of the parts of the module: what works and what doesn't, on
// the Diagnostics page (the fields diag) and as events of BB3+ when a part doesn't
// work at the start or stops working.

#include "module.h"

// The parts. The order is the one of the Diagnostics page of the project: the
// fields diag.errors, diag.warnings and diag.not_checked have a bit for each.
typedef enum {
    DIAG_DIN,        // the I/O expander PCAL9714 of the digital inputs
    DIAG_DOUT,       // the switch TLE75008 of the digital outputs
    DIAG_AOUT,       // the alarm of the DAC7760 of AOUT1 and AOUT2
    DIAG_AFE,        // the AFE3+: its I/O expander PCAL9714 and relay driver TLE75004
    DIAG_AMPLIFIERS, // the isolated amplifiers of AIN1 and AIN2, on the AFE3+
    DIAG_ADC,        // the ADC ADS131E04, on the AFE3+
    DIAG_EEPROM,     // the EEPROM M24C32, the calibration
    DIAG_MCU,        // the supply of the MCU
    DIAG_RESET,      // the reason of the last reset
    DIAG_NUM_ITEMS
} diag_item_t;

// Called by module_init, after the runtime is started.
void diag_init(void);

// From the main loop: the state again, once per second, and the steps of the write
// test.
void diag_tick(void);

// Starts the write test of the EEPROM. It is done in steps between the passes of
// the main loop: the ring of the ADC readings is only 16 ms long at the highest
// rate.
void diag_check(void);

#endif // DIAG_H
