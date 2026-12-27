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

#include "../board.h"

////////////////////////////////////////////////////////////////////////////////
// AFE3 relay driver TLE75004 (tle7500x.c)

#define AFE3_RELAY_CS_CODE 0b000

// OUT0_LS: ISEL5#2
// OUT1_LS: ISEL5#4
// OUT2_LS: ISEL#2
// OUT3_LS: ISEL#4
#define OUTPUTS_MASK 0x0F

static uint8_t relay_outputs;

bool hw_afe3_relay_init(void) {
    // the reset clears the OUT register
    relay_outputs = 0;
    return tle7500x_init(AFE3_RELAY_CS_CODE);
}

bool afe3_relay_check(void) {
    return tle7500x_check(AFE3_RELAY_CS_CODE);
}

bool hw_afe3_relay_set_outputs(uint8_t outputs) {
    outputs &= OUTPUTS_MASK;
    if (!tle7500x_write_outputs(AFE3_RELAY_CS_CODE, outputs)) {
        return false;
    }
    relay_outputs = outputs;
    return true;
}

uint8_t hw_afe3_relay_get_outputs(void) {
    return relay_outputs;
}
