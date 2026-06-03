/*
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <eez/conf-internal.h>

#include "dib-bridge-spi.h"

#if defined(EEZ_PLATFORM_CM5_RASPI)

static void *dib_bridge_spi_init(uint16_t moduleType) {
    return nullptr;
}

static int dib_bridge_spi_transmit(void *context, uint8_t *in_data, uint8_t *out_data, int data_length) {
    return -1;
}

DibBridge g_dibBridgeSPI = {
    dib_bridge_spi_init,
    dib_bridge_spi_transmit
};

#endif