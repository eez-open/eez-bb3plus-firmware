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

#include "board.h"

////////////////////////////////////////////////////////////////////////////////
// Digital outputs DOUT1 .. DOUT8: OUT0 .. OUT7 of the high-side switch
// TLE75008 (tle7500x.c)

#define DOUT_CS_CODE 0b101

static uint8_t dout_state;

bool dout_hw_init(void) {
    // the reset clears the OUT register
    dout_state = 0;
    return tle7500x_init(DOUT_CS_CODE);
}

bool dout_check(void) {
    return tle7500x_check(DOUT_CS_CODE);
}

bool hw_dout_write(uint8_t state) {
    if (!tle7500x_write_outputs(DOUT_CS_CODE, state)) {
        return false;
    }
    dout_state = state;
    return true;
}

uint8_t hw_dout_get(void) {
    return dout_state;
}
