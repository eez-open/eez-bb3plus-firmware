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

#include <eez/conf-internal.h>
#include <eez/core/os.h>

#include <bb3/platform/touch.h>

int g_last_touch_x;
int g_last_touch_y;
int g_last_touch_pressed;
uint32_t g_touch_cnt_rate;

void add_touch_point() {
    static uint32_t cnt;
    cnt++;
    static uint32_t last_tick;
    uint32_t tick = eez::millis();
    if (tick - last_tick >= 1000) {
        last_tick = tick;
        g_touch_cnt_rate = cnt;
        cnt = 0;
    }
}
