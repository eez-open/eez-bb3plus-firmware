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

#if defined(EEZ_PLATFORM_CM5_RASPI)

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <atomic>

#include <bb3/platform/button.h>
#include <bb3/system.h>
#include <bb3/debug_log.h>

#include "i2c.h"
#include "ioexp.h"

#define RETRY_INTERVAL_MS 1000U
#define POLL_INTERVAL_MS 5U

#define TCA9554A_ADDRESS 0x39
#define TCA9554A_INPUT_REG 0x00
#define TCA9554A_OUTPUT_REG 0x01
#define TCA9554A_CONFIG_REG 0x03

static std::atomic<bool> g_initialized;
static uint64_t g_nextInitAttemptMs;
static uint64_t g_nextPollMs;

static bool writeRegister(uint8_t reg, uint8_t value) {
	return i2c_write_register(TCA9554A_ADDRESS, reg, &value, 1);
}

static bool init() {
	if (!i2c_open()) {
		return false;
	}

	if (!writeRegister(TCA9554A_CONFIG_REG, 0x3f) || !writeRegister(TCA9554A_OUTPUT_REG, 0xff)) {
		eez::debug_log::report("error", "platform", -1, "TCA9554A: initialization failed: %s", strerror(errno));
		return false;
	}

	DebugLogInfo(eez::debug_log::LEVEL_BASIC, "platform", "TCA9554A: initialized at 0x%02x", TCA9554A_ADDRESS);
	return true;
}

void ioexp_init() {
	if (init()) {
		g_initialized = true;
	}
}

void ioexp_tick() {
	uint64_t now = eez::monotonicMilliseconds();

	if (!g_initialized) {
		if (now < g_nextInitAttemptMs) {
			return;
		}
		g_nextInitAttemptMs = now + RETRY_INTERVAL_MS;
		if (!init()) {
			return;
		}
		g_initialized = true;
	}
	if (now < g_nextPollMs) {
		return;
	}
	g_nextPollMs = now + POLL_INTERVAL_MS;

	uint8_t inputs;
	if (!i2c_read_register(TCA9554A_ADDRESS, TCA9554A_INPUT_REG, &inputs, 1)) {
		eez::debug_log::report("error", "platform", -1, "TCA9554A: input read failed: %s", strerror(errno));
		g_initialized = false;
		g_nextInitAttemptMs = now + RETRY_INTERVAL_MS;
		return;
	}

	for (int i = 0; i < 4; i++) {
		eez::platform::g_userSwitchPressed[i] = (inputs & (1U << i)) == 0;
	}
}

#endif
