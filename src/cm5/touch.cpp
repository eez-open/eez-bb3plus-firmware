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

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <atomic>

#include <eez/core/os.h>
#include <eez/gui/gui.h>
#include <eez/gui/scrolling.h>
#include <eez/platform/touch.h>

#include <bb3/platform/touch.h>
#include <bb3/platform/touch_tracker.h>
#include <bb3/debug_log.h>

#include "touch-gslX680_311_5_F.h"

#include "i2c.h"

#define GSL1680_ADDRESS 0x40

#define GSL_TOUCH_DATA_REG 0x80
#define GSL_PAGE_REG 0xf0
#define GSL_RESET_REG 0xe0
#define GSL_CLEAR_REG 0x80
#define GSL_CLEAR_REG_2 0xe4
#define GSL_STATUS_REG 0xbc

#define MAX_TOUCHES 10
#define TOUCH_DATA_SIZE (4 + MAX_TOUCHES * 4)

using eez::platform::touch::TouchTracker;

// set by the "touch" thread
static std::atomic<bool> g_touch_initialized;
static std::atomic<bool> g_touch_init_done;

static int gsl_write(uint8_t reg, const uint8_t *data, size_t length) {
    return i2c_write_register(GSL1680_ADDRESS, reg, data, length) ? 0 : -1;
}

static int gsl_read(uint8_t reg, uint8_t *data, size_t length) {
    return i2c_read_register(GSL1680_ADDRESS, reg, data, length) ? 0 : -1;
}

static int gsl_clear_registers() {
    uint8_t value;

    value = 0x88;
    if (gsl_write(GSL_RESET_REG, &value, 1) < 0) return -1;
    eez::sleepMs(2);
    value = 0x01;
    if (gsl_write(GSL_CLEAR_REG, &value, 1) < 0) return -1;
    eez::sleepMs(1);
    value = 0x04;
    if (gsl_write(GSL_CLEAR_REG_2, &value, 1) < 0) return -1;
    eez::sleepMs(1);
    value = 0x00;
    if (gsl_write(GSL_RESET_REG, &value, 1) < 0) return -1;
    eez::sleepMs(2);
    return 0;
}

static int gsl_reset() {
    uint8_t value[4] = {0, 0, 0, 0};
    uint8_t one;

    one = 0x88;
    if (gsl_write(GSL_RESET_REG, &one, 1) < 0) return -1;
    eez::sleepMs(1);
    one = 0x04;
    if (gsl_write(GSL_CLEAR_REG_2, &one, 1) < 0) return -1;
    if (gsl_write(GSL_STATUS_REG, value, sizeof(value)) < 0) return -1;
    eez::sleepMs(2);
    return 0;
}

static int gsl_load_firmware() {
    uint8_t data[128];
    size_t data_length = 0;
    uint8_t batch_start = 0;
    size_t i;

    for (i = 0; i < sizeof(GSLX680_FW) / sizeof(GSLX680_FW[0]); i++) {
        uint8_t offset = GSLX680_FW[i].offset;
        uint32_t value = (uint32_t)GSLX680_FW[i].val;

        if (offset == GSL_PAGE_REG) {
            if (data_length > 0 && gsl_write(batch_start, data, data_length) < 0) return -1;
            data_length = 0;
            data[0] = (uint8_t)value;
            if (gsl_write(GSL_PAGE_REG, data, 1) < 0) return -1;
            continue;
        }
        if (data_length == 0) batch_start = offset;
        if (offset != (uint8_t)(batch_start + data_length) ||
            data_length + 4 > sizeof(data)) {
            if (data_length > 0 && gsl_write(batch_start, data, data_length) < 0) return -1;
            batch_start = offset;
            data_length = 0;
        }
        data[data_length++] = (uint8_t)(value & 0xff);
        data[data_length++] = (uint8_t)((value >> 8) & 0xff);
        data[data_length++] = (uint8_t)((value >> 16) & 0xff);
        data[data_length++] = (uint8_t)((value >> 24) & 0xff);
    }
    if (data_length > 0 && gsl_write(batch_start, data, data_length) < 0) {
        return -1;
    }
    return 0;
}

static int gsl_start() {
    const uint8_t value[4] = {0, 0, 0, 1};

    if (gsl_write(GSL_RESET_REG, value, sizeof(value)) < 0) return -1;
    eez::sleepMs(3);
    return 0;
}

static int gsl_init() {
    if (gsl_clear_registers() < 0 || gsl_reset() < 0 ||
        gsl_load_firmware() < 0 || gsl_start() < 0) return -1;
    return 0;
}

static int gsl_read_touch_data(TouchTracker::Point *points, int *count) {
    uint8_t data[TOUCH_DATA_SIZE];
    int i;

    if (gsl_read(GSL_TOUCH_DATA_REG, data, sizeof(data)) < 0) return -1;
    *count = data[0] & 0x0f;
    if (*count > MAX_TOUCHES) *count = MAX_TOUCHES;
    for (i = 0; i < *count; i++) {
        int offset = 4 + i * 4;
        points[i].x = (((int)data[offset + 1] << 8) | data[offset]) & 0x0fff;
        points[i].y = (((int)data[offset + 3] << 8) | data[offset + 2]) & 0x0fff;
    }
    return 0;
}

static uint8_t gsl1680_touch_init(void) {
    if (!i2c_open()) {
        return 1;
    }

    eez::sleepMs(20);

    DebugLogInfo(eez::debug_log::LEVEL_BASIC, "platform", "GSL1680: initializing at 0x%02x", GSL1680_ADDRESS);
    uint32_t start = eez::millis();
    if (gsl_init() < 0) {
        eez::debug_log::report("error", "platform", -1, "GSL1680: initialization failed");
        return 1;
    }

    g_touch_initialized = true;
    DebugLogInfo(eez::debug_log::LEVEL_BASIC, "platform", "GSL1680: initialized in %u ms", (unsigned)(eez::millis() - start));
    return 0;
}

// While a list is dragged or the screens of a page swipe follow the finger, the
// release is not delayed (TouchTracker), otherwise the list or the screens
// would stop for that time (and the frames until the release is read) after
// the finger is lifted and then suddenly continue. Splitting the touch is
// harmless here: touch down catches the list which is still moving, and while
// the screens still move a touch where the finger was lifted is ignored (as an
// accidental double tap).
static bool isReleasedAtOnce() {
    return eez::gui::isTouchScrollDragging() || eez::gui::isPageSwipeActive();
}

// read errors that last longer are a release
#define TOUCH_MAX_READ_ERROR_MS 50

void eez::platform::touch::readTouchScreen(TouchState &state) {
    static TouchTracker g_tracker;
    static uint32_t g_lastReadOkMs;

    if (!g_touch_initialized) {
        return;
    }

    TouchTracker::Point points[MAX_TOUCHES];
    int count = 0;
    uint32_t tick = eez::millis();
    bool isRead = gsl_read_touch_data(points, &count) == 0;
    if (isRead) {
        g_lastReadOkMs = tick;
    } else {
        count = 0;
    }
    // a read error keeps the last state, unless the errors persist
    if (isRead || tick - g_lastReadOkMs >= TOUCH_MAX_READ_ERROR_MS) {
        g_tracker.update(points, count, tick, isReleasedAtOnce());
    }

    state = g_tracker.getState();
    add_touch_point();
    g_last_touch_x = state.isPressed ? state.x : 0;
    g_last_touch_y = state.isPressed ? state.y : 0;
    g_last_touch_pressed = state.isPressed ? 1 : 0;
}

bool touch_is_init_done() {
    return g_touch_init_done;
}

// the controller initialization takes a while, the boot doesn't wait for it
void touch_init() {
    static eez::Thread g_initThread;
    g_initThread.start("touch", [] {
        gsl1680_touch_init();
        g_touch_init_done = true;
    });
}
