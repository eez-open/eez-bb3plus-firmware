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

#pragma once

#include <stdint.h>
#include <stdlib.h>

namespace eez {
namespace uart {

void init();
void tick();

// executes the received SCPI input, called from the SCPI thread
void onScpiInputAvailable();

void refresh();
void reinit();
void disable();

// called from SCPI
bool transmit(uint8_t *data, uint16_t size, uint32_t timeout, int *err);
bool receive(uint8_t *data, uint16_t size, uint16_t &n, int *err);

void initScpi();
void onQueueMessage(uint32_t type, uint32_t param);

enum UartMode {
	UART_MODE_BUFFER,
	UART_MODE_SCPI,
	UART_MODE_BOOKMARK,
};

#ifdef EEZ_PLATFORM_SIMULATOR
void simulatorPut(const char *text, size_t textLen);
#endif

} // uart
} // eez
