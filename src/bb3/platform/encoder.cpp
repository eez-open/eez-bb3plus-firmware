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

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <atomic>

#include <bb3/system.h>
#include <eez/core/util.h>

#include <bb3/platform/encoder.h>

#include <bb3/platform/button.h>

#include <eez/platform/simulator/events.h>

#include <bb3/firmware.h>

namespace eez {
namespace platform {
namespace encoder {

// written by the thread that reads SYSMCU frames, read by the GUI thread
static std::atomic<int> g_counter;
static std::atomic<float> g_speed;
#if defined(EEZ_PLATFORM_SIMULATOR)
static std::atomic<int> g_position;
static std::atomic<bool> g_isMouseWheel{true};
static std::atomic<bool> g_isMouseOverKnob;
#endif

// a click (the middle mouse button, SIMUlator:ENCoder, the switch of a remote
// GUI) until the GUI thread reads it; the simulator writes the mouse state in
// every frame
static std::atomic<bool> g_clicked;
// the switch of a remote GUI (setRemoteButtonState)
static std::atomic<bool> g_remoteButtonPressed;
#if defined(EEZ_PLATFORM_CM5_RASPI)
static bool g_hardwareButtonPressed;
static bool g_hardwareClicked;
#endif

////////////////////////////////////////////////////////////////////////////////

static bool isButtonClicked();
static int getCounter();
static void addCounter(int counter);

////////////////////////////////////////////////////////////////////////////////

void read(int &counter, bool &clicked) {
    clicked = isButtonClicked();
    counter = getCounter();
}

float getSpeed() {
    return g_speed;
}

void write(int counter, bool clicked) {
#if defined(EEZ_PLATFORM_SIMULATOR)
	if (counter != 0) {
		g_isMouseWheel = !g_isMouseOverKnob;
	}
#endif
	addCounter(counter);
	if (clicked) {
		g_clicked = true;
	}
}

#if defined(EEZ_PLATFORM_SIMULATOR)
void turnKnob(int counter) {
    if (counter != 0) {
        g_isMouseWheel = false;
        addCounter(counter);
    }
}

void setMouseOverKnob(bool isOver) {
    g_isMouseOverKnob = isOver;
}

bool isMouseWheel() {
    return g_isMouseWheel;
}

int getPosition() {
    return g_position;
}
#endif

void setRemoteButtonState(bool pressed) {
    if (!g_remoteButtonPressed.exchange(pressed) && pressed) {
        g_clicked = true;
    }
}

#if defined(EEZ_PLATFORM_CM5_RASPI)
void write(int counter) {
    addCounter(counter);
}

void setButtonState(bool pressed) {
    if (pressed && !g_hardwareButtonPressed) {
        g_hardwareClicked = true;
    }
    g_hardwareButtonPressed = pressed;
}
#endif

////////////////////////////////////////////////////////////////////////////////

bool isButtonPressed() {
    if (g_remoteButtonPressed) {
        return true;
    }

#if defined(EEZ_PLATFORM_CM5_RASPI)
    return g_hardwareButtonPressed;
#endif

#if defined(EEZ_PLATFORM_SIMULATOR)
    return eez::platform::simulator::isMiddleButtonPressed();
#endif
}

static bool isButtonClicked() {
    bool clicked = g_clicked.exchange(false);
#if defined(EEZ_PLATFORM_CM5_RASPI)
    clicked = clicked || g_hardwareClicked;
    g_hardwareClicked = false;
#endif
    return clicked;

}

static int getCounter() {
    return g_counter.exchange(0);
}

// The speed is the exponential average of the time per detent. The counts
// come in frames (every 17 ms from SYSMCU, every display frame in the
// simulator), a frame with n counts after dt ms is taken as n detents of
// dt / n ms each. A pause or a change of direction starts again from slow
// turning, so the first detent after it always moves by the smallest step.
static const uint32_t PAUSE_MS = 300;
static const float AVERAGE_WEIGHT = 0.35f;

static void updateSpeed(int counter, uint32_t timeMs) {
    static int g_lastSign;
    static uint32_t g_lastTimeMs;
    static float g_msPerDetent;

    int sign = counter > 0 ? 1 : -1;
    int detents = abs(counter);
    uint32_t elapsedMs = timeMs - g_lastTimeMs;

    if (sign != g_lastSign || elapsedMs > PAUSE_MS) {
        g_msPerDetent = PAUSE_MS;
    } else {
        float msPerDetent = MAX(1.0f * elapsedMs / detents, 1.0f);
        g_msPerDetent = msPerDetent + (g_msPerDetent - msPerDetent) * powf(1.0f - AVERAGE_WEIGHT, 1.0f * detents);
    }

    g_lastSign = sign;
    g_lastTimeMs = timeMs;

    g_speed = 1000.0f / g_msPerDetent;
}

static void addCounter(int counter) {
    if (counter != 0) {
        // the speed first, the GUI thread reads it after the counter
        updateSpeed(counter, millis());
        g_counter += counter;
#if defined(EEZ_PLATFORM_SIMULATOR)
        g_position += counter;
#endif
    }
}

} // namespace encoder
} // namespace platform
} // namespace eez
