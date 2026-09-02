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

#if OPTION_DISPLAY && OPTION_ENCODER

#include <math.h>
#include <stdio.h>

#include <bb3/system.h>
#include <eez/core/util.h>

#include <bb3/mcu/encoder.h>

#include <bb3/mcu/button.h>

#include <eez/platform/simulator/events.h>

#include <bb3/firmware.h>
#include <bb3/channel_dispatcher.h>
#include <bb3/persist_conf.h>

namespace eez {
namespace mcu {
namespace encoder {

static volatile int g_counter;

bool g_accelerationEnabled = false;
float g_range;
float g_step;

bool g_simulatorClicked;
#if defined(EEZ_PLATFORM_CM5_RASPI)
static bool g_hardwareButtonPressed;
static bool g_hardwareClicked;
#endif

////////////////////////////////////////////////////////////////////////////////

static bool isButtonClicked();
static int getCounter();
static int getAcceleratedCounter(int increment);

////////////////////////////////////////////////////////////////////////////////

void read(int &counter, bool &clicked) {
    clicked = isButtonClicked();
    counter = getCounter();
}

void enableAcceleration(bool enable, float range, float step) {
    g_accelerationEnabled = enable;
    g_range = range;
    g_step = step;
}

void write(int counter, bool clicked) {
	g_counter += getAcceleratedCounter(counter);
	g_simulatorClicked = clicked;
}

#if defined(EEZ_PLATFORM_CM5_RASPI)
void write(int counter) {
    g_counter += getAcceleratedCounter(counter);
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
#if defined(EEZ_PLATFORM_CM5_RASPI)
    return g_hardwareButtonPressed;
#endif

#if defined(EEZ_PLATFORM_SIMULATOR)
    return eez::platform::simulator::isMiddleButtonPressed();
#endif
}

static bool isButtonClicked() {
    bool clicked = g_simulatorClicked;
    g_simulatorClicked = false;
#if defined(EEZ_PLATFORM_CM5_RASPI)
    clicked = clicked || g_hardwareClicked;
    g_hardwareClicked = false;
#endif
    return clicked;

}

static int getCounter() {
    int counter = g_counter;
    g_counter = 0;
    return counter;
}

static int getAcceleratedCounter(int increment) {
    if (increment == 0 || !g_accelerationEnabled) {
        return increment;
    }

    static int g_lastSign = 0;
    int sign = increment > 0 ? 1 : -1;
    bool diffSign = sign != g_lastSign;
    g_lastSign = sign;

    static uint32_t g_lastTimeMs = 0;
    uint32_t currentTimeMs = millis();
    float dt = 1.0f * (currentTimeMs - g_lastTimeMs) * sign / increment;
    g_lastTimeMs = currentTimeMs;

    const float MIN_DT_MS = 8;
    const float MAX_DT_MS = 150;

    if (diffSign) {
        dt = MAX_DT_MS;
    } else {
        dt = clamp(dt, MIN_DT_MS, MAX_DT_MS);
    }

    // Heuristic: when dt is MIN_DT_MS and speed options is MAX_MOVING_SPEED then 1/2 rotation (= 12 pulses) should give us full range.
    const float MIN_VELOCITY = 1.0f;
    const float MAX_VELOCITY = g_range / 12.0f / g_step;

    uint8_t speedOption = increment > 0 ? persist_conf::devConf.encoderMovingSpeedUp : persist_conf::devConf.encoderMovingSpeedDown;
    float maxVelocity = remap(
        1.0f * speedOption, 
        1.0f * MIN_MOVING_SPEED, MAX_VELOCITY / (MAX_MOVING_SPEED - MIN_MOVING_SPEED + 1), 
        1.0f * MAX_MOVING_SPEED, MAX_VELOCITY);

    float velocity = remap(dt, MIN_DT_MS, maxVelocity, MAX_DT_MS, MIN_VELOCITY);
    if (velocity < 1.0f) {
        velocity = 1.0f;
    }

    return (int)(increment * velocity);
}

} // namespace encoder
} // namespace mcu
} // namespace eez

#endif
