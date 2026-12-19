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

#include <atomic>
#include <stdint.h>

#include <bb3/tasks.h>

#include <bb3/conf.h>
#include <bb3/conf_advanced.h>

#include <bb3/module/module.h>
#include <eez/core/util.h>

#include <bb3/persist_conf.h>
#include <bb3/temp_sensor.h>
#include <bb3/power_channels.h>
#include <bb3/console.h>

namespace eez {

extern bool g_isBooted;
extern bool g_bootTestSuccess;
extern std::atomic<bool> g_shutdownInProgress;
    
void boot();
bool test();
bool testMaster();
bool reset();
void standBy();
void restart();
// restart() was called (the shutdown page)
bool isRestarting();
// the exit code of the process: 10 after restart(), otherwise 0
int getExitCode();
// Shutdown, and the instrument is powered off (platform::powerOff).
void powerOff();
// Shutdown, and Linux is restarted (platform::reboot).
void reboot();

extern bool g_autoRecallExecuted;
extern bool g_autoRecallFinished;

extern TestResult g_masterTestResult;
extern uint8_t g_numMasterErrors;
static const size_t MASTER_ERROR_MESSAGE_SIZE = 100;
extern char g_masterErrorMessage[MASTER_ERROR_MESSAGE_SIZE];


void onControlThreadMessage(ControlThreadMessage type, uint32_t param);

void initChannels();

bool powerUp();
void powerDown();
void powerDownOnlyPowerChannels();
void powerDownChannels(bool onlyPowerChannels = false);
extern bool g_powerIsUp;
void changePowerState(bool up);
void powerDownBySensor();

bool resetState();

bool autoRecall(int recallOptions = 0);

void onProtectionTripped();

void tick();

void setQuesBits(int bit_mask, bool on);
void setOperBits(int bit_mask, bool on);

enum RLState { RL_STATE_LOCAL = 0, RL_STATE_REMOTE = 1, RL_STATE_RW_LOCK = 2 };

extern RLState g_rlState;

// The client of a remote interface (ethernet, serial) disconnected: the remote
// state ends (LOCal), so a client that is gone can't leave the front panel
// locked; the lock of SYSTem:KLOCk stays.
void onRemoteClientDisconnected();

} // namespace eez
