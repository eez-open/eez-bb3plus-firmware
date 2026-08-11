/*
 * EEZ Modular Firmware
 * Copyright (C) 2015-present, Envox d.o.o.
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

#if OPTION_FAN

#include <bb3/fan.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/power_channels.h>
#include <bb3/psu/scpi/psu.h>
#include <bb3/psu/temperature.h>
#include <bb3/psu/persist_conf.h>

#include <bb3/system.h>

#if defined(EEZ_PLATFORM_STM32)
#include <i2c.h>
#endif

#include <bb3/psu/psu.h>
#include <bb3/psu/gui/psu.h>
#include <bb3/psu/gui/page_sys_settings.h>

#include <bb3/gui/document.h>

namespace eez {
namespace aux_ps {
namespace fan {

////////////////////////////////////////////////////////////////////////////////

TestResult g_testResult = TEST_FAILED;

int g_rpm = 0;

////////////////////////////////////////////////////////////////////////////////

void init() {
}

bool test() {
	g_testResult = TEST_OK;
    return true;
}

void getIMonMax(float &iMonMax, float &iMax) {
	using namespace psu;
    iMonMax = 0;
    iMax = 0;
	for (int i = 0; i < CH_NUM; ++i) {
        if (power_channels::isOutputEnabled(i)) {
            if (power_channels::getIMonLast(i) > iMonMax) {
                iMonMax = power_channels::getIMonLast(i);
            }
        }
        if (power_channels::getIMax(i) > iMax) {
            iMax = power_channels::getIMax(i);
        }
	}
}

void tick() {
}

float readTemperature() {
	return NAN;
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
