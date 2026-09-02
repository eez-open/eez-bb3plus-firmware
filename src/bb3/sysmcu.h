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

extern bool g_persistConfReady;

// bit per slot (bit 0 is DIB1), set if SYSMCU found no module in the slot
extern uint32_t g_emptyDibSlots;

// user sw
extern bool g_user_sw1;
extern bool g_user_sw2;
extern bool g_user_sw3;
extern bool g_user_sw4;

// encoder
extern int32_t g_encoder_value;
extern bool g_encoder_sw;

extern bool g_touch_irq;

extern uint32_t g_debugSysmcuSpiSuccess;
extern uint32_t g_debugSysmcuSpiError;
