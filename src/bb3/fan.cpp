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

#if OPTION_FAN

#include <bb3/fan.h>

#include <bb3/firmware.h>
#include <bb3/power_channels.h>
#include <bb3/scpi/scpi.h>
#include <bb3/temperature.h>
#include <bb3/persist_conf.h>

#include <bb3/system.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/page_sys_settings.h>

#include <bb3/gui/document.h>

namespace eez {
namespace aux_ps {
namespace fan {

////////////////////////////////////////////////////////////////////////////////

// no fan control yet, the fan is reported as not installed
TestResult g_testResult = TEST_SKIPPED;

int g_rpm = 0;

////////////////////////////////////////////////////////////////////////////////

void init() {
}

bool test() {
	g_testResult = TEST_SKIPPED;
    return true;
}

void tick() {
}

} // namespace fan
} // namespace aux_ps
} // namespace eez

#endif

namespace eez {
namespace aux_ps {
namespace fan {

FanStatus getStatus() {
#if OPTION_FAN
	if (aux_ps::fan::g_testResult == TEST_FAILED || aux_ps::fan::g_testResult == TEST_WARNING) {
		return FAN_STATUS_INVALID;
	} else if (aux_ps::fan::g_testResult == TEST_OK) {
		return FAN_STATUS_VALID;
	} else if (aux_ps::fan::g_testResult == TEST_NONE) {
		return FAN_STATUS_TESTING;
	} else {
		return FAN_STATUS_NOT_INSTALLED;
	}
#else
	return FAN_STATUS_NOT_INSTALLED;
#endif
}

} // namespace fan
} // namespace aux_ps
} // namespace eez
