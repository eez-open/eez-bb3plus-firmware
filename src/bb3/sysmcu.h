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

#include <atomic>

// The state received from SYSMCU (cm5/sysmcu.cpp).

// bit per slot (bit 0 is DIB1), set if SYSMCU found no module in the slot
extern uint32_t g_emptyDibSlots;

// encoder, for the debug page (platform::encoder counts the detents)
extern int32_t g_encoder_value;
extern bool g_encoder_sw;

// the coupling relays (platform.h, the CM5 implementation): the request sent
// in every frame, the relays SYSMCU switched and SYSMCU_COUPLING_STATUS_*
extern uint32_t g_sysmcuCouplingRequest;
extern uint32_t g_sysmcuCouplingRelays;
extern uint32_t g_sysmcuCouplingStatus;

// the AC power of the modules (platform.h, the CM5 implementation): requested
// in every frame (SYSMCU_HOST_AC_POWER), its state is in g_sysmcuStatus
// (SYSMCU_STATUS_AC_POWER, SYSMCU_STATUS_AC_POWER_BUSY)
extern bool g_sysmcuAcPowerRequest;

// the backlight of the display (platform.h, the CM5 implementation), sent in
// every frame: SYSMCU_BACKLIGHT_ON | the brightness in percent, 0 is off,
// SYSMCU_BACKLIGHT_KEEP until setBacklight is called
extern std::atomic<uint32_t> g_sysmcuBacklight;

// the fan and the temperature (platform.h, the CM5 implementation): the fan
// level sent in every frame (-1: none, SYSMCU keeps its own level), and from
// the last frame SYSMCU_STATUS_*, the fan level and speed, the temperature in
// 0.01 oC; g_sysmcuLastFrameMs is the time of that frame
// (monotonicMilliseconds, 0 before the first one), g_sysmcuLastTickMs the
// time of the last sysmcu_tick
extern int32_t g_sysmcuFanRequest;
extern uint32_t g_sysmcuStatus;
extern uint32_t g_sysmcuFanLevel;
extern uint32_t g_sysmcuFanRpm;
extern int32_t g_sysmcuTemperature;
extern uint64_t g_sysmcuLastFrameMs;
extern uint64_t g_sysmcuLastTickMs;

// SYSMCU and the mainboard, from the last frame: the version of the firmware
// ((major << 8) | minor, 0 if not known) and SYSMCU_BOARD_REVISION_*
extern uint32_t g_sysmcuFirmwareVersion;
extern uint32_t g_sysmcuBoardRevision;

extern uint32_t g_debugSysmcuSpiSuccess;
extern uint32_t g_debugSysmcuSpiError;
