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

#include <math.h>

#include <eez/conf-internal.h>

#include <bb3/fan.h>

#include <bb3/firmware.h>
#include <bb3/persist_conf.h>
#include <bb3/platform/platform.h>
#include <bb3/power_channels.h>
#include <bb3/scpi/regs.h>
#include <bb3/scpi/scpi.h>
#include <bb3/temperature.h>

namespace eez {
namespace fan {

using namespace scpi;

////////////////////////////////////////////////////////////////////////////////

// TEST_SKIPPED: not installed, TEST_NONE: testing
TestResult g_testResult = TEST_SKIPPED;

static const uint32_t TICK_INTERVAL_MS = 1000;

static uint32_t g_lastTickMs;
static uint32_t g_testStartMs;
// since when the fan doesn't turn while it is driven (failed: since when it
// turns), 0 if not
static uint32_t g_changeSinceMs;

static float g_autoLevel;
static int g_level;
static int g_rpm;

////////////////////////////////////////////////////////////////////////////////

static void startTest(uint32_t now) {
    g_testResult = TEST_NONE;
    g_testStartMs = now;
    g_changeSinceMs = 0;
}

static void fail() {
    g_testResult = TEST_FAILED;
    g_changeSinceMs = 0;
    generateError(SCPI_ERROR_FAN_TEST_FAILED);
    setQuesBits(QUES_FAN, true);
}

static void notInstalled() {
    g_testResult = TEST_SKIPPED;
    setQuesBits(QUES_FAN, false);
}

// The level one source asks for: none (0) below its START, or FAN_MIN_LEVEL
// within the hysteresis while the fan runs; from START to FULL from
// FAN_MIN_LEVEL to 100 %. A NAN temperature asks for nothing.
static float getSourceLevel(float temperature, float start, float full, bool running) {
    if (isNaN(temperature)) {
        return 0;
    }
    if (temperature < start) {
        return running && temperature >= start - FAN_TEMP_HYSTERESIS ? FAN_MIN_LEVEL : 0;
    }
    float level = FAN_MIN_LEVEL + (temperature - start) * (100.0f - FAN_MIN_LEVEL) / (full - start);
    return level > 100.0f ? 100.0f : level;
}

static float getAutoTargetLevel() {
    bool running = g_autoLevel > 0;

    float target = 0;

    for (int i = 0; i < CH_NUM; i++) {
        float level = getSourceLevel(power_channels::getTemperature(i), FAN_CH_TEMP_START, FAN_CH_TEMP_FULL, running);
        if (level > target) {
            target = level;
        }
    }

    float level = getSourceLevel(temperature::sensors[temp_sensor::SYSMCU].temperature, FAN_SYSMCU_TEMP_START, FAN_SYSMCU_TEMP_FULL, running);
    if (level > target) {
        target = level;
    }

    level = getSourceLevel(temperature::sensors[temp_sensor::CM5].temperature, FAN_CM5_TEMP_START, FAN_CM5_TEMP_FULL, running);
    if (level > target) {
        target = level;
    }

    return target;
}

// The target level with the ramps: the fan starts at once (at least at
// FAN_MIN_LEVEL) and stops at once from FAN_MIN_LEVEL.
static void updateAutoLevel(float dt) {
    float target = getAutoTargetLevel();
    if (target > g_autoLevel) {
        g_autoLevel = g_autoLevel < FAN_MIN_LEVEL ? target : fminf(target, g_autoLevel + FAN_LEVEL_RAMP_UP * dt);
    } else if (target < g_autoLevel) {
        if (target == 0 && g_autoLevel <= FAN_MIN_LEVEL) {
            g_autoLevel = 0;
        } else {
            g_autoLevel = fmaxf(fmaxf(target, FAN_MIN_LEVEL), g_autoLevel - FAN_LEVEL_RAMP_DOWN * dt);
        }
    }
}

static bool isHighCurrentCalibrated() {
    for (int i = 0; i < CH_NUM; i++) {
        if (power_channels::isHighCurrentCalibrated(i)) {
            return true;
        }
    }
    return false;
}

static void checkFan(const platform::FanState &state, uint32_t now) {
    if (!state.installed) {
        // no fan controller: SYSMCU firmware without the fan control, or
        // SYSMCU doesn't answer (e.g. while its firmware is updated)
        if (g_testResult != TEST_SKIPPED) {
            notInstalled();
        }
        return;
    }

    if (g_testResult == TEST_SKIPPED) {
        startTest(now);
        return;
    }

    if (g_testResult == TEST_NONE) {
        if (now - g_testStartMs >= FAN_TEST_DURATION_MS) {
            if (state.stall || state.rpm == 0) {
                fail();
            } else {
                g_testResult = TEST_OK;
            }
        }
        return;
    }

    // a change of the state counts after FAN_FAILED_DELAY_MS
    bool changed = g_testResult == TEST_OK ? state.stall : state.rpm > 0 && !state.stall;
    if (!changed) {
        g_changeSinceMs = 0;
        return;
    }
    if (g_changeSinceMs == 0) {
        g_changeSinceMs = now;
        return;
    }
    if (now - g_changeSinceMs < FAN_FAILED_DELAY_MS) {
        return;
    }

    if (g_testResult == TEST_OK) {
        fail();
    } else {
        g_testResult = TEST_OK;
        g_changeSinceMs = 0;
        setQuesBits(QUES_FAN, false);
    }
}

////////////////////////////////////////////////////////////////////////////////

void init() {
}

bool test() {
    uint32_t now = millis();
    g_lastTickMs = now;
    if (platform::getFanState().installed) {
        startTest(now);
        platform::setFanLevel(FAN_TEST_LEVEL);
    } else {
        g_testResult = TEST_SKIPPED;
    }
    return true;
}

void tick() {
    uint32_t now = millis();
    uint32_t elapsedMs = now - g_lastTickMs;
    if (elapsedMs < TICK_INTERVAL_MS) {
        return;
    }
    g_lastTickMs = now;

    platform::FanState state = platform::getFanState();
    checkFan(state, now);

    g_level = state.installed ? state.level : 0;
    g_rpm = state.installed ? state.rpm : 0;

    updateAutoLevel(elapsedMs / 1000.0f);

    int level;
    if (isHighCurrentCalibrated()) {
        level = FAN_CALIBRATION_LEVEL;
    } else if (g_testResult == TEST_NONE) {
        level = FAN_TEST_LEVEL;
    } else if (persist_conf::devConf.fanMode == FAN_MODE_MANUAL) {
        level = persist_conf::devConf.fanManualLevel;
    } else {
        level = (int)roundf(g_autoLevel);
    }
    platform::setFanLevel(level);
}

FanStatus getStatus() {
	if (g_testResult == TEST_FAILED || g_testResult == TEST_WARNING) {
		return FAN_STATUS_INVALID;
	} else if (g_testResult == TEST_OK) {
		return FAN_STATUS_VALID;
	} else if (g_testResult == TEST_NONE) {
		return FAN_STATUS_TESTING;
	} else {
		return FAN_STATUS_NOT_INSTALLED;
	}
}

int getLevel() {
    return g_level;
}

int getRpm() {
    return g_rpm;
}

int getMode() {
    return persist_conf::devConf.fanMode;
}

void setMode(int mode) {
    persist_conf::setFanMode((uint8_t)mode);
}

int getManualLevel() {
    return persist_conf::devConf.fanManualLevel;
}

void setManualLevel(int level) {
    persist_conf::setFanManualLevel((uint8_t)level);
}

} // namespace fan
} // namespace eez
