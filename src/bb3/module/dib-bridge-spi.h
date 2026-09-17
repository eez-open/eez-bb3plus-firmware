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

#include "module-bridge.h"

extern ModuleBridge g_dibBridgeSPI;

#if defined(EEZ_PLATFORM_CM5_RASPI)
// The SPI exchanges per slot (NUM_SLOTS), for the DIB debug page
// (gui/debug_info.cpp): the ticks, the waits for the module IRQ line, the
// transfers without and with an error
extern uint32_t g_debugDIBTick[];
extern uint32_t g_debugDIBWaitForIrq[];
extern uint32_t g_debugDIBSpiSuccess[];
extern uint32_t g_debugDIBSpiError[];
#endif
