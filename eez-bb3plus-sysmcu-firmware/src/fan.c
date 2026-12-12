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

/*
 * EMC2301 fan controller (Microchip DS20006532A) in Direct Setting mode: the
 * Fan Setting register sets the PWM duty cycle, the TACH Reading registers
 * give the speed. The RPM-based control algorithm and the watchdog of the
 * chip are not used: the watchdog drives the full duty cycle, which is the
 * slowest speed on this board (see fan_setting()).
 */

#include "main.h"

#include "fan.h"
#include "sysmcu_protocol.h"

extern I2C_HandleTypeDef hi2c1;

#define EMC2301_ADDRESS (0x2F << 1)

#define REG_FAN_SETTING      0x30 // PWM duty cycle, 0x00 = 0 %, 0xFF = 100 %
#define REG_FAN_CONFIG1      0x32 // ENAG, RANGE, EDGES, UPDATE
#define REG_TACH_READING_HI  0x3E // count bits 12..5
#define REG_TACH_READING_LO  0x3F // count bits 4..0 in bits 7..3
#define REG_PRODUCT_ID       0xFD
#define REG_MANUFACTURER_ID  0xFE

#define PRODUCT_ID_EMC2301 0x37
#define MANUFACTURER_ID    0x5D

// ENAG = 0 (Direct Setting mode), RANGE = 00 (500 RPM minimum, TACH count
// multiplier 1), EDGES = 01 (5 edges, 2 pole fan), UPDATE = 011 (400 ms)
#define FAN_CONFIG1 0x0B

// RPM = 3932160 * m / COUNT for a 2 pole fan, 5 edges, 32.768 kHz, m = 1
#define TACH_RPM_FACTOR 3932160UL
// the count at and above this means the fan turns slower than the minimum
// of the range (or not at all, the count stops at 0x1FFF)
#define TACH_COUNT_MAX 0x1FFF

#define I2C_TIMEOUT_MS 10
#define POLL_INTERVAL_MS 500
#define INIT_RETRY_INTERVAL_MS 1000

// a stopped fan needs this long to spin up after the level goes up
#define SPIN_UP_TIME_MS 4000

static bool controller_ok;
static uint32_t last_init_tick;
static uint32_t last_poll_tick;

static bool request_received;
static uint32_t request_tick;
static uint32_t requested_level = FAN_POWER_UP_LEVEL;

static uint32_t level; // the level written to the controller
static bool level_written;
static uint32_t spin_up_tick; // when the level went up from 0

static uint32_t rpm;
static bool stall;

static bool write_reg(uint8_t reg, uint8_t value) {
	return HAL_I2C_Mem_Write(&hi2c1, EMC2301_ADDRESS, reg, I2C_MEMADD_SIZE_8BIT, &value, 1, I2C_TIMEOUT_MS) == HAL_OK;
}

static bool read_reg(uint8_t reg, uint8_t *value) {
	return HAL_I2C_Mem_Read(&hi2c1, EMC2301_ADDRESS, reg, I2C_MEMADD_SIZE_8BIT, value, 1, I2C_TIMEOUT_MS) == HAL_OK;
}

// The PWM output drives the fan voltage regulator of the mainboard, a higher
// duty cycle gives a lower speed.
static uint8_t fan_setting(uint32_t level_percent) {
	return (uint8_t)((100 - level_percent) * 255 / 100);
}

static bool controller_init(void) {
	uint8_t product_id;
	uint8_t manufacturer_id;
	if (!read_reg(REG_PRODUCT_ID, &product_id) || !read_reg(REG_MANUFACTURER_ID, &manufacturer_id)) {
		return false;
	}
	if (product_id != PRODUCT_ID_EMC2301 || manufacturer_id != MANUFACTURER_ID) {
		return false;
	}
	if (!write_reg(REG_FAN_CONFIG1, FAN_CONFIG1)) {
		return false;
	}
	level_written = false;
	return true;
}

static bool read_tach(void) {
	// reading the high byte latches the low byte
	uint8_t hi;
	uint8_t lo;
	if (!read_reg(REG_TACH_READING_HI, &hi) || !read_reg(REG_TACH_READING_LO, &lo)) {
		return false;
	}

	uint32_t count = ((uint32_t)hi << 5) | (lo >> 3);
	if (count == 0 || count >= TACH_COUNT_MAX) {
		rpm = 0;
	} else {
		rpm = TACH_RPM_FACTOR / count;
	}
	return true;
}

static uint32_t target_level(uint32_t now) {
	if (request_received && now - request_tick >= FAN_LINK_LOST_TIMEOUT_MS) {
		return FAN_LINK_LOST_LEVEL;
	}
	return requested_level;
}

void fan_init(void) {
	last_init_tick = HAL_GetTick();
	controller_ok = controller_init();
	fan_tick();
}

void fan_on_request(uint32_t level_percent) {
	if (level_percent > 100) {
		level_percent = 100;
	}
	requested_level = level_percent;
	request_tick = HAL_GetTick();
	request_received = true;
}

void fan_tick(void) {
	uint32_t now = HAL_GetTick();

	if (!controller_ok) {
		if (now - last_init_tick < INIT_RETRY_INTERVAL_MS) {
			return;
		}
		last_init_tick = now;
		controller_ok = controller_init();
		if (!controller_ok) {
			rpm = 0;
			stall = false;
			return;
		}
	}

	uint32_t new_level = target_level(now);
	if (!level_written || new_level != level) {
		if (!write_reg(REG_FAN_SETTING, fan_setting(new_level))) {
			controller_ok = false;
			return;
		}
		// a stopped fan gets the spin up time again when the level goes up
		if (!level_written || (new_level > level && rpm == 0)) {
			spin_up_tick = now;
		}
		level = new_level;
		level_written = true;
	}

	if (now - last_poll_tick >= POLL_INTERVAL_MS) {
		last_poll_tick = now;
		if (!read_tach()) {
			controller_ok = false;
			return;
		}
		stall = level > 0 && rpm == 0 && now - spin_up_tick >= SPIN_UP_TIME_MS;
	}
}

uint32_t fan_status(void) {
	if (!controller_ok) {
		return 0;
	}
	return SYSMCU_STATUS_FAN_CONTROLLER | (stall ? SYSMCU_STATUS_FAN_STALL : 0);
}

uint32_t fan_level(void) {
	return level;
}

uint32_t fan_rpm(void) {
	return rpm;
}
