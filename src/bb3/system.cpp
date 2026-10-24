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
#include <string.h>

#include <chrono>

#include <eez/core/os.h>

#include <bb3/system.h>
#include <bb3/firmware.h>
#include <bb3/conf_advanced.h>

namespace eez {

uint64_t monotonicMilliseconds() {
    using namespace std::chrono;
    return (uint64_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// CM5: the serial number of the Raspberry Pi (device tree), the simulator:
// a fixed number.
const char *getSerialNumber() {
	static char g_serialNumber[32 + 1] = { 0 };
	if (!g_serialNumber[0]) {
#if defined(EEZ_PLATFORM_CM5_RASPI)
		FILE *file = fopen("/proc/device-tree/serial-number", "r");
		if (file) {
			size_t n = fread(g_serialNumber, 1, sizeof(g_serialNumber) - 1, file);
			fclose(file);
			g_serialNumber[n] = 0;
			// it ends with a NUL (device tree string), maybe a newline
			for (size_t i = 0; i < n; i++) {
				if (g_serialNumber[i] < '0' || g_serialNumber[i] > 'z') {
					g_serialNumber[i] = 0;
					break;
				}
			}
		}
		if (!g_serialNumber[0]) {
			stringCopy(g_serialNumber, sizeof(g_serialNumber), "unknown");
		}
#else
		stringCopy(g_serialNumber, sizeof(g_serialNumber), "000000000000000000000001");
#endif
	}

	return g_serialNumber;
}

const char *getCpuRevision() {
	static char g_cpuRevision[32] = { 0 };
	if (!g_cpuRevision[0]) {
#if defined(EEZ_PLATFORM_CM5_RASPI)
		char model[128] = { 0 };
		FILE *file = fopen("/proc/device-tree/model", "r");
		if (file) {
			size_t n = fread(model, 1, sizeof(model) - 1, file);
			fclose(file);
			model[n] = 0;
		}
		const char *rev = strstr(model, " Rev ");
		if (rev) {
			stringCopy(g_cpuRevision, sizeof(g_cpuRevision), rev + 5);
			// it ends with a NUL (device tree string), maybe a newline
			for (char *p = g_cpuRevision; *p; p++) {
				if (*p == '\n' || *p == '\r' || *p == ' ') {
					*p = 0;
					break;
				}
			}
		}
		if (!g_cpuRevision[0]) {
			stringCopy(g_cpuRevision, sizeof(g_cpuRevision), "unknown");
		}
#else
		stringCopy(g_cpuRevision, sizeof(g_cpuRevision), "N/A");
#endif
	}

	return g_cpuRevision;
}

} // namespace eez
