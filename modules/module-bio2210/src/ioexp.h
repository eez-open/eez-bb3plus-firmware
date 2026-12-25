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

#ifndef IOEXP_H
#define IOEXP_H

////////////////////////////////////////////////////////////////////////////////
// ioexp.c - the I/O expander FXL6408 (IC5) on I2C1. Its pins GPIO0 .. GPIO6
// drive the low-side switches SW1 .. SW7 (ULN2003), GPIO7 sets the voltage of the
// +VIO supply of the digital inputs and outputs.
//
// The expander is checked at the start, before any switch is used, and then its
// registers one by one, all of them once per second. The module works without it, only
// the switches and the +VIO voltage don't. diag.c reports the result to BB3+.

#include "module.h"
#include "hw.h"

#define IOEXP_ADDRESS 0x43

typedef enum {
    IOEXP_OK,
    // I2C errors, see ioexp_diag_t.i2c
    IOEXP_NO_ANSWER,
    // another device than the FXL6408 answers at its address
    IOEXP_WRONG_ID,
    // a register reads back different than written
    IOEXP_WRONG_REGISTER,
    // one or more switch pins are not connected to the ULN2003, the others work
    IOEXP_OPEN_PINS
} ioexp_status_t;

typedef struct {
    ioexp_status_t status;
    // the last I2C error
    hw_i2c_result_t i2c;
    // the value of the ID register, 0 if it was not read
    uint8_t id;
    // IOEXP_WRONG_REGISTER
    uint8_t reg;
    uint8_t written;
    uint8_t read;
    // the pins without a connection, bit 0 - SW1
    uint8_t open_pins;
    // since the start: the failed transfers, and how many times the expander
    // lost its settings (its supply or its reset line) and got them again
    uint32_t num_errors;
    uint32_t num_resets;
} ioexp_diag_t;

// The check and the settings: all the switches off, +VIO 1.8 V.
void ioexp_init(void);
// From the main loop: the changes of the function generator and the check. An expander
// that didn't work and answers again gets the state of the switches and of +VIO.
void ioexp_tick(void);

// The whole check again, with the pins (it needs the switches off). false if one
// of them is on.
bool ioexp_check(void);

void ioexp_get_diag(ioexp_diag_t *diag);

// The switches, bit 0 - SW1, 1 - on. Return false if the expander doesn't take it,
// the state stays.
bool ioexp_set_switches(uint8_t state);
uint8_t ioexp_get_switches(void);

// The function generator drives the switches of the mask with this state, the others and
// the ones it leaves have the state of ioexp_set_switches. ioexp_tick writes the change to
// the expander, without waiting for the I2C bus.
void ioexp_set_funcgen(uint8_t mask, uint8_t state);
// the switches as they are, with the ones of the function generator
uint8_t ioexp_get_output(void);
uint8_t ioexp_get_funcgen_mask(void);

// +VIO 3.3 V (true) or 1.8 V
bool ioexp_set_vio_3v3(bool on);
bool ioexp_is_vio_3v3(void);

// BB3+ inhibit: the switches off while inhibited, the state is kept
void ioexp_set_inhibited(bool inhibited);

#endif // IOEXP_H
