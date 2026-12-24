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

// The touch goes to platform::touch::inject, the encoder to platform::encoder,
// the user switches to DeviceAppContext::tickUserSwitches (readUserSwitch).
// g_mutex protects which connection pressed what.

#include <eez/conf-internal.h>

#include <atomic>
#include <mutex>

#include <eez/core/os.h>
#include <eez/gui/gui.h>
#include <eez/platform/touch.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/remote_input.h>
#include <bb3/platform/encoder.h>
#include <bb3/push/display_stream.h>

namespace eez {
namespace gui {
namespace remote_input {

// the connection that pressed, nullptr: released
static std::mutex g_mutex;
static scpi_t *g_touchOwner;
static scpi_t *g_encoderSwitchOwner;
static scpi_t *g_userSwitchOwners[NUM_USER_SWITCHES];

// the position of the touch in the window
static int g_touchX;
static int g_touchY;

// the user switches: pressed, and a press the GUI thread didn't read yet
static std::atomic<bool> g_userSwitchPressed[NUM_USER_SWITCHES];
static std::atomic<bool> g_userSwitchPressNotRead[NUM_USER_SWITCHES];

// the time (millis) of the last input, for the icon of the notifications bar
static std::atomic<bool> g_hadInput;
static std::atomic<uint32_t> g_lastInputTime;

static void noteInput() {
    g_lastInputTime = millis();
    g_hadInput = true;
}

int getDisplayWidth() {
    return g_deviceAppContext.rect.w;
}

int getDisplayHeight() {
    return g_deviceAppContext.rect.h;
}

void touch(scpi_t *context, int x, int y, bool pressed) {
    noteInput();
    std::lock_guard<std::mutex> lock(g_mutex);
    // the display is the rectangle of the device app context, in the
    // simulator a part of the window
    g_touchX = g_deviceAppContext.rect.x + x;
    g_touchY = g_deviceAppContext.rect.y + y;
    g_touchOwner = pressed ? context : nullptr;
    platform::touch::inject(pressed, g_touchX, g_touchY);
}

void turnEncoder(int steps) {
    noteInput();
    platform::encoder::write(steps, false);
}

void setEncoderSwitch(scpi_t *context, bool pressed) {
    noteInput();
    std::lock_guard<std::mutex> lock(g_mutex);
    g_encoderSwitchOwner = pressed ? context : nullptr;
    platform::encoder::setRemoteButtonState(pressed);
}

static void setUserSwitchState(int index, bool pressed) {
    if (pressed) {
        g_userSwitchPressNotRead[index] = true;
    }
    g_userSwitchPressed[index] = pressed;
}

void setUserSwitch(scpi_t *context, int index, bool pressed) {
    noteInput();
    std::lock_guard<std::mutex> lock(g_mutex);
    g_userSwitchOwners[index] = pressed ? context : nullptr;
    setUserSwitchState(index, pressed);
}

void onConnectionClosed(scpi_t *context) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_touchOwner == context) {
        g_touchOwner = nullptr;
        platform::touch::inject(false, g_touchX, g_touchY);
    }
    if (g_encoderSwitchOwner == context) {
        g_encoderSwitchOwner = nullptr;
        platform::encoder::setRemoteButtonState(false);
    }
    for (int i = 0; i < NUM_USER_SWITCHES; i++) {
        if (g_userSwitchOwners[i] == context) {
            g_userSwitchOwners[i] = nullptr;
            setUserSwitchState(i, false);
        }
    }
}

bool isUserSwitchPressed(int index) {
    return g_userSwitchPressed[index];
}

bool readUserSwitch(int index) {
    bool pressNotRead = g_userSwitchPressNotRead[index].exchange(false);
    return g_userSwitchPressed[index] || pressNotRead;
}

RemoteDisplayState getRemoteDisplayState() {
    if (g_hadInput && millis() - g_lastInputTime < REMOTE_INPUT_SHOWN_MS) {
        return REMOTE_DISPLAY_CONTROLLED;
    }
    if (push::getDisplaySubscribers() > 0) {
        return REMOTE_DISPLAY_VIEWED;
    }
    return REMOTE_DISPLAY_NONE;
}

} // namespace remote_input

// the icon of the notifications bar of the main page
void data_remote_display_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((int)remote_input::getRemoteDisplayState());
    }
}

} // namespace gui
} // namespace eez
