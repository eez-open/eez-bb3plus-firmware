/*
* EEZ Middleware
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

#include <bb3/mcu/battery.h>

#include <bb3/psu/psu.h>

#include <scpi/scpi.h>

namespace eez {
namespace mcu {
namespace battery {

TestResult g_testResult;
float g_battery;

void init() {
}

bool test() {
	g_testResult = TEST_SKIPPED;
	return true;
}

void tick() {
}

} // namespace battery
} // namespace mcu
} // namespace eez
