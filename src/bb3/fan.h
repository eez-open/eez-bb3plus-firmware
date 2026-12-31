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

#include <eez/core/os.h>

// The cooling fan. SYSMCU drives it (platform::setFanLevel), BB3+ decides
// the level every second in the control thread:
// - Auto mode: from the temperatures of the power channels, SYSMCU and CM5,
//   a curve per source (FAN_..._TEMP_START/FULL in conf_advanced.h), the
//   highest level wins.
// - Manual mode: the level set by the user.
// - In both modes: FAN_CALIBRATION_LEVEL while a high current range of a power
//   channel is calibrated (power_channels::isHighCurrentCalibrated). The mode
//   doesn't change, its level is used again after it.
// The mode and the manual level are in /config.txt (persist_conf).
//
// At boot the fan runs FAN_TEST_DURATION_MS at FAN_TEST_LEVEL, the test fails
// if it doesn't turn. Later a fan that stops turning while it is driven fails
// too (SCPI error 630, QUES bit FAN); it is OK again when it turns.

#define FAN_MODE_AUTO 0
#define FAN_MODE_MANUAL 1

// SYSTem:FAN:STATus? and the Select widgets of the GUI
enum FanStatus {
    FAN_STATUS_INVALID,
    FAN_STATUS_VALID,
    FAN_STATUS_TESTING,
    FAN_STATUS_NOT_INSTALLED
};

namespace eez {
namespace fan {

extern TestResult g_testResult;

void init();
bool test();
void tick();

FanStatus getStatus();

// the level the fan is driven at now, in %
int getLevel();
// 0 when the fan doesn't turn or isn't installed
int getRpm();

int getMode();
void setMode(int mode);
// the level of the Manual mode, 0 .. 100 %
int getManualLevel();
void setManualLevel(int level);

} // namespace fan
} // namespace eez
