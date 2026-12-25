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

#ifndef PINS_H
#define PINS_H

////////////////////////////////////////////////////////////////////////////////
// pins.c - who uses the digital output pins. A pin is a digital output, unless
// something else takes it: the function generator (a pin in the FUNCgen mode),
// PWM, the clock output, the UART or the SPI master. A pin that is in use is not
// taken from its user: the command fails with BB3_SCPI_ERROR_SETTINGS_CONFLICT.

#include "module.h"

typedef enum {
    PIN_USER_DOUT,
    PIN_USER_FUNCGEN,
    PIN_USER_PWM,   // DOUT4 .. DOUT7
    PIN_USER_CLOCK, // DOUT6
    PIN_USER_UART,  // DOUT1
    PIN_USER_SPI    // DOUT2, DOUT3 and the chip select
} pin_user_t;

// all the pins digital outputs, low
void pins_init(void);

// The pin (0 - DOUT1) for the user, 0 or BB3_SCPI_ERROR_SETTINGS_CONFLICT if
// another one has it. Taken again by the same user: nothing changes.
bb3_scpi_error_t pins_take(uint8_t pin, pin_user_t user);
// The pin is a digital output again, if the user has it.
void pins_release(uint8_t pin, pin_user_t user);
pin_user_t pins_get_user(uint8_t pin);

// The pins of the function generator that have the pulses of a timer (hw_pulse_write),
// bit 0 - DOUT1. The others have the state of the digital outputs.
void pins_set_funcgen_pulses(uint8_t mask);

// The pins that don't have the state of the digital outputs (bit 0 - DOUT1):
// PWM, clock, UART and SPI. The ones of the function generator are not in it.
uint8_t pins_get_used(void);

// BB3+ inhibit: all the pins low while inhibited, also the ones of the PWM, the
// clock, the UART and the SPI. The state and the users are kept.
void pins_set_inhibited(bool inhibited);
bool pins_is_inhibited(void);

#endif // PINS_H
