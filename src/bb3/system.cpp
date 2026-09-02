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

#include <eez/conf-internal.h>

#include <stdio.h>

#include <eez/core/os.h>

#include <bb3/system.h>
#include <bb3/firmware.h>
#include <bb3/conf_advanced.h>

namespace eez {

void delay(uint32_t millis) {

	osDelay(millis);
}

const char *getSerialNumber() {
	static char g_serialNumber[24 + 1] = { 0 };
	if (!g_serialNumber[0]) {

		uint32_t idw0 = 0x00000000;
		uint32_t idw1 = 0x00000000;
		uint32_t idw2 = 0x00000001;

		snprintf(g_serialNumber, 9, "%08X", (unsigned int)idw0);
		snprintf(g_serialNumber + 8, 9, "%08X", (unsigned int)idw1);
		snprintf(g_serialNumber + 16, 9, "%08X", (unsigned int)idw2);

		g_serialNumber[24] = 0;
	}

	return g_serialNumber;
}

} // namespace eez
