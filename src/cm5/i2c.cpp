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
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <atomic>
#include <mutex>

#include "i2c.h"

#include <bb3/debug_log.h>

// hardware I2C (RP1 I2C6, overlays/bb3-touch-i2c.dts), fallback to bit-banged i2c-gpio bus
static const char *I2C_DEVICES[] = { "/dev/i2c-10", "/dev/i2c-8" };
#define I2C_MAX_WRITE_LENGTH 128U

static std::mutex g_openMutex;
static std::atomic<int> g_fd{-1};

bool i2c_open() {
	std::lock_guard<std::mutex> lock(g_openMutex);
	if (g_fd >= 0) {
		return true;
	}

	int fd = -1;
	for (const char *device : I2C_DEVICES) {
		fd = open(device, O_RDWR | O_CLOEXEC);
		if (fd >= 0) {
			DebugLogInfo(eez::debug_log::LEVEL_BASIC, "platform", "I2C: using %s", device);
			break;
		}
		eez::debug_log::report("error", "platform", -1, "I2C: cannot open %s: %s", device, strerror(errno));
	}
	if (fd < 0) {
		return false;
	}

	g_fd = fd;
	return true;
}

static bool transfer(struct i2c_msg *messages, unsigned count) {
	int fd = g_fd;
	if (fd < 0) {
		errno = EBADF;
		return false;
	}

	struct i2c_rdwr_ioctl_data data = {};
	data.msgs = messages;
	data.nmsgs = count;
	return ioctl(fd, I2C_RDWR, &data) == (int)count;
}

bool i2c_write_register(uint8_t address, uint8_t reg, const uint8_t *data, size_t length) {
	if (length > I2C_MAX_WRITE_LENGTH) {
		errno = EINVAL;
		return false;
	}

	uint8_t buffer[1 + I2C_MAX_WRITE_LENGTH];
	buffer[0] = reg;
	if (length > 0) {
		memcpy(buffer + 1, data, length);
	}

	struct i2c_msg message = {};
	message.addr = address;
	message.len = (uint16_t)(length + 1);
	message.buf = buffer;
	return transfer(&message, 1);
}

bool i2c_read_register(uint8_t address, uint8_t reg, uint8_t *data, size_t length) {
	// register address write + data read in one transaction (repeated start)
	struct i2c_msg messages[2] = {};
	messages[0].addr = address;
	messages[0].len = 1;
	messages[0].buf = &reg;
	messages[1].addr = address;
	messages[1].flags = I2C_M_RD;
	messages[1].len = (uint16_t)length;
	messages[1].buf = data;
	return transfer(messages, 2);
}

#endif
