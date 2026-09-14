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

// The state received from SYSMCU (cm5/sysmcu.cpp).

// bit per slot (bit 0 is DIB1), set if SYSMCU found no module in the slot
extern uint32_t g_emptyDibSlots;

// encoder, for the debug page (platform::encoder counts the detents)
extern int32_t g_encoder_value;
extern bool g_encoder_sw;

extern uint32_t g_debugSysmcuSpiSuccess;
extern uint32_t g_debugSysmcuSpiError;
