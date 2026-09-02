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

// The last touch and the rate of the touch events, for the debug info in the
// GUI. The touch driver (cm5/touch.cpp) sets them.
extern int g_last_touch_x;
extern int g_last_touch_y;
extern int g_last_touch_pressed;
extern uint32_t g_touch_cnt_rate;

// the driver calls it for every touch event
void add_touch_point();
