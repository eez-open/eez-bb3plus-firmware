/*
 * EEZ BB3+ Application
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

/*
 * The relays of the r1B4 mainboard: the FXL6408 GPIO expander (IC27, I2C1
 * address 0x43) drives them through the ULN2003 (IC28), a high output
 * energizes the relay:
 *
 *   GPIO0  K7 SRA       GPIO4  K5 SER
 *   GPIO1  K6 CGND      GPIO5  K4 PAR
 *   GPIO2  K1 PWR_SSTART  GPIO6  K3 PAR3
 *   GPIO3  K2 PWR_DIRECT  GPIO7  not connected
 *
 * The coupling relays are the bits of coupling_relays.h. The ~RST of the
 * FXL6408 is ~RESET_OUT of the mainboard supervisor: after a reset its pins
 * are inputs with pull-downs, all relays are off. fxl6408_tick finds such a
 * reset and writes the outputs again.
 */

#ifndef FXL6408_H
#define FXL6408_H

#include <stdbool.h>
#include <stdint.h>

#define FXL6408_RELAY_PWR_SSTART (1u << 2)
#define FXL6408_RELAY_PWR_DIRECT (1u << 3)

// the pins that drive a relay, GPIO7 stays an input
#define FXL6408_RELAYS_MASK 0x7Fu

// Checks the device ID and makes the relay pins outputs, all off. False if
// the FXL6408 doesn't answer.
bool fxl6408_init(void);

// True after fxl6408_init found the FXL6408.
bool fxl6408_present(void);

// The relays to energize (FXL6408_RELAY_* and the coupling relays). A failed
// write, or one while an earlier one is still failed, is done by fxl6408_tick.
void fxl6408_write(uint8_t relays);

// True when the FXL6408 has the relays of the last fxl6408_write (no failed
// write is waiting for a retry).
bool fxl6408_written(void);

// Retries a failed write every 100 ms, and every second checks the registers
// and writes them again if they are not what was written (the FXL6408 was
// reset).
void fxl6408_tick(void);

#endif /* FXL6408_H */
