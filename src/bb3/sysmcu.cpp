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

#include <stdint.h>

#include <bb3/sysmcu.h>
#include <eez-bb3plus-sysmcu-firmware/src/sysmcu_protocol.h>

uint32_t g_emptyDibSlots;

uint32_t g_sysmcuCouplingRequest;
uint32_t g_sysmcuCouplingRelays;
uint32_t g_sysmcuCouplingStatus;

bool g_sysmcuAcPowerRequest;

std::atomic<uint32_t> g_sysmcuBacklight{SYSMCU_BACKLIGHT_KEEP};

int32_t g_sysmcuFanRequest = -1;
uint32_t g_sysmcuStatus;
uint32_t g_sysmcuFanLevel;
uint32_t g_sysmcuFanRpm;
int32_t g_sysmcuTemperature;
uint64_t g_sysmcuLastFrameMs;
uint64_t g_sysmcuLastTickMs;

uint32_t g_sysmcuFirmwareVersion;
uint32_t g_sysmcuBoardRevision;

// encoder
int32_t g_encoder_value;
bool g_encoder_sw;

uint32_t g_debugSysmcuSpiSuccess;
uint32_t g_debugSysmcuSpiError;
