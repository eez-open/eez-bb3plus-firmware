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

#define NUM_DIB_DEBUG_SLOTS 5

extern uint32_t g_debugDIBTick[NUM_DIB_DEBUG_SLOTS];
extern uint32_t g_debugDIBWaitForIrq[NUM_DIB_DEBUG_SLOTS];
extern uint32_t g_debugDIBSpiSuccess[NUM_DIB_DEBUG_SLOTS];
extern uint32_t g_debugDIBSpiError[NUM_DIB_DEBUG_SLOTS];

extern uint32_t g_debug_dib_adc_sps_rate[NUM_DIB_DEBUG_SLOTS];
extern uint32_t g_debug_dib_transfer_rate[NUM_DIB_DEBUG_SLOTS];
extern uint32_t g_debug_dib_adc_sps_rx_rate[NUM_DIB_DEBUG_SLOTS];
extern uint32_t g_debug_dib_adc_samples_skipped[NUM_DIB_DEBUG_SLOTS];
