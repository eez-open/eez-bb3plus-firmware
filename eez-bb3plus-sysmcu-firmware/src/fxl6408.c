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

#include "main.h"

#include "fxl6408.h"

extern I2C_HandleTypeDef hi2c1;

// ADDR pin to GND
#define FXL6408_ADDRESS (0x43 << 1)

#define REG_DEVICE_ID     0x01 // bits 7..5 manufacturer ID, 4..2 firmware revision
#define REG_IO_DIRECTION  0x03 // 1: output
#define REG_OUTPUT_STATE  0x05 // 1: high
#define REG_OUTPUT_HIGH_Z 0x07 // 1: high impedance (the reset value 0xFF)

#define MANUFACTURER_ID_MASK 0xE0
#define MANUFACTURER_ID      0xA0 // 101b, Fairchild

#define I2C_TIMEOUT_MS 10
#define CHECK_INTERVAL_MS 1000
// a failed write again after this long (a missing FXL6408 would hold the main
// loop for the I2C timeouts in every tick)
#define RETRY_INTERVAL_MS 100

static bool present;
static uint8_t outputs;
// the registers are not known to hold what fxl6408 wants
static bool write_pending;
static uint32_t last_check_tick;

static bool write_reg(uint8_t reg, uint8_t value) {
	return HAL_I2C_Mem_Write(&hi2c1, FXL6408_ADDRESS, reg, I2C_MEMADD_SIZE_8BIT, &value, 1, I2C_TIMEOUT_MS) == HAL_OK;
}

static bool read_reg(uint8_t reg, uint8_t *value) {
	return HAL_I2C_Mem_Read(&hi2c1, FXL6408_ADDRESS, reg, I2C_MEMADD_SIZE_8BIT, value, 1, I2C_TIMEOUT_MS) == HAL_OK;
}

// The output state first: the pins become outputs at the levels wanted.
static bool write_registers(void) {
	return write_reg(REG_OUTPUT_STATE, outputs) &&
		write_reg(REG_OUTPUT_HIGH_Z, (uint8_t)~FXL6408_RELAYS_MASK) &&
		write_reg(REG_IO_DIRECTION, FXL6408_RELAYS_MASK);
}

static bool registers_ok(void) {
	uint8_t direction;
	uint8_t state;
	uint8_t high_z;
	return read_reg(REG_IO_DIRECTION, &direction) && direction == FXL6408_RELAYS_MASK &&
		read_reg(REG_OUTPUT_HIGH_Z, &high_z) && high_z == (uint8_t)~FXL6408_RELAYS_MASK &&
		read_reg(REG_OUTPUT_STATE, &state) && (state & FXL6408_RELAYS_MASK) == outputs;
}

bool fxl6408_init(void) {
	uint8_t id;
	present = read_reg(REG_DEVICE_ID, &id) && (id & MANUFACTURER_ID_MASK) == MANUFACTURER_ID;
	if (!present) {
		return false;
	}

	outputs = 0;
	write_pending = !write_registers();
	last_check_tick = HAL_GetTick();
	return true;
}

bool fxl6408_present(void) {
	return present;
}

bool fxl6408_written(void) {
	return !write_pending;
}

void fxl6408_write(uint8_t relays) {
	if (!present) {
		return;
	}

	outputs = relays & FXL6408_RELAYS_MASK;
	if (!write_pending) {
		write_pending = !write_reg(REG_OUTPUT_STATE, outputs);
		if (write_pending) {
			last_check_tick = HAL_GetTick();
		}
	}
}

void fxl6408_tick(void) {
	if (!present) {
		return;
	}

	uint32_t tick = HAL_GetTick();
	if (tick - last_check_tick < (write_pending ? RETRY_INTERVAL_MS : CHECK_INTERVAL_MS)) {
		return;
	}
	last_check_tick = tick;

	if (write_pending || !registers_ok()) {
		write_pending = !write_registers();
	}
}
