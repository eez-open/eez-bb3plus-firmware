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

#pragma once

#include <stdint.h>

#if !defined(EEZ_PLATFORM_SIMULATOR) && !defined(EEZ_PLATFORM_STM32) && !defined(EEZ_PLATFORM_CM5_RASPI)
#define EEZ_PLATFORM_STM32
#endif

#include <bb3/tasks.h>

#include <bb3/psu/conf.h>
#include <bb3/psu/conf_advanced.h>
#include <bb3/psu/conf_user.h>

#include <bb3/index.h>
#include <bb3/firmware.h>
#include <eez/core/util.h>
#include <eez/core/debug.h>

#include <bb3/psu/persist_conf.h>
#include <bb3/psu/temp_sensor.h>
#include <bb3/psu/power_channels.h>
#include <bb3/psu/serial.h>

/// Namespace for the everything from the EEZ.
namespace eez {

extern bool g_autoRecallExecuted;
extern bool g_autoRecallFinished;

extern TestResult g_masterTestResult;
extern uint8_t g_numMasterErrors;
static const size_t MASTER_ERROR_MESSAGE_SIZE = 100;
extern char g_masterErrorMessage[MASTER_ERROR_MESSAGE_SIZE];

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)
char *getConfFilePath(const char *file_name);
#endif

void generateError(int16_t error);
void generateChannelError(int16_t error, int powerChannelIndex);

void onSdCardFileChangeHook(const char *filePath1, const char *filePath2 = nullptr);

/// PSU firmware.
namespace psu {

void init();

void onThreadMessage(uint8_t type, uint32_t param);

void initChannels();

bool powerUp();
void powerDown();
void powerDownOnlyPowerChannels();
void powerDownChannels(bool onlyPowerChannels = false);
extern bool g_powerIsUp;
void changePowerState(bool up);
void powerDownBySensor();

bool psuReset();

bool autoRecall(int recallOptions = 0);

void onProtectionTripped();

void tick();

void setQuesBits(int bit_mask, bool on);
void setOperBits(int bit_mask, bool on);


extern volatile bool g_insideInterruptHandler;

enum RLState { RL_STATE_LOCAL = 0, RL_STATE_REMOTE = 1, RL_STATE_RW_LOCK = 2 };

extern RLState g_rlState;

extern void (*g_diagCallback)();

#if defined(EEZ_PLATFORM_SIMULATOR)
namespace simulator {

void init();
void tick();

void setTemperature(int sensor, float value);
float getTemperature(int sensor);

void exit();

} // namespace simulator
#endif

} // namespace psu
} // namespace eez
