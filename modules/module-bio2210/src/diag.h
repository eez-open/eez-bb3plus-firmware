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

#ifndef DIAG_H
#define DIAG_H

////////////////////////////////////////////////////////////////////////////////
// diag.c - the state of the parts of the module: what works and what doesn't, on
// the Diagnostics page (the fields diag), as SCPI (DIAGnostic:MODule?) and as
// events of BB3+ when it changes. The module starts and runs without the parts
// that don't work.

#include "module.h"

// The parts. The order is the one of the Diagnostics page of the project: the
// fields diag.errors and diag.warnings have a bit for each.
typedef enum {
    DIAG_CLOCK,     // the 10 MHz clock of BB3+
    DIAG_SUPPLY,    // the analog supply of the MCU, the reference of its ADC and DAC
    DIAG_I2C_LINES, // SCL, SDA and SMBA
    DIAG_IOEXP,     // the I/O expander (ioexp.h)
    DIAG_EEPROM,    // the EEPROM (eeprom.h)
    DIAG_CLAMP,     // a voltage above +VIO on a digital pin
    DIAG_ADC,       // the readings of the analog inputs
    DIAG_START,     // the peripherals of the MCU
    DIAG_RESET,     // the reason of the last reset
    DIAG_NUM_ITEMS
} diag_item_t;

typedef enum {
    DIAG_OK,
    DIAG_WARNING, // needs attention
    DIAG_ERROR    // doesn't work
} diag_status_t;

// Called by module_init: the check of the EEPROM, before the calibration is read
// from it. The I/O expander has its own (ioexp_init).
void diag_init(void);

// From the main loop, after protocol_init: the state again, and the events for the
// parts whose state changed.
void diag_tick(void);

// Checks the I/O expander and the EEPROM again, with a write to the EEPROM. false
// if a switch is on, the check needs them off (ioexp_check).
bool diag_check(void);

diag_status_t diag_get_status(diag_item_t item);

// The name of the part with what is known about it, for people.
#define DIAG_TEXT_SIZE 160
void diag_get_text(diag_item_t item, char *text, size_t size);

void diag_update_fields(module_diag_t *fields);

#endif // DIAG_H
