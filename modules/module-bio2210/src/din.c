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

#include "din.h"
#include "hw.h"

static volatile uint8_t enabled;

void din_init(void) {
    din_reset();
}

void din_reset(void) {
    enabled = DIN_ALL;
}

void din_set_enabled(uint8_t pins) {
    enabled = pins;
}

uint8_t din_get_enabled(void) {
    return enabled;
}

uint8_t din_mask(uint8_t state) {
    return state & enabled;
}

uint8_t din_read(void) {
    return din_mask(hw_din_read());
}
