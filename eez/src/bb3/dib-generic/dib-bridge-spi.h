/*
 * Copyright (C) 2026-present, Envox d.o.o.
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

#include "dib-bridge.h"

extern DibBridge g_dibBridgeSPI;

extern uint32_t g_debugDIB1Tick;
extern uint32_t g_debugDIB1WaitForIrq;
extern uint32_t g_debugDIB1SpiSuccess;
extern uint32_t g_debugDIB1SpiError;

extern uint32_t g_debug_dib1_adc_sps_rate;
extern uint32_t g_debug_dib1_transfer_rate;
extern uint32_t g_debug_dib1_adc_sps_rx_rate;
extern uint32_t g_debug_dib1_adc_samples_skipped;
