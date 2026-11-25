/*
 * EEZ DIB MIO168+ firmware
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

#include "board.h"

// EEPROM M24C32 on I2C1 (100 kHz): 4 KB, 16-bit memory address, 32 byte
// pages, up to 5 ms write cycle. Chip enable pins E2..E0 are low, write
// control is low (writes enabled).

extern I2C_HandleTypeDef hi2c1;

#define EEPROM_I2C_ADDRESS 0xA0 // 1010 000x
#define EEPROM_PAGE_SIZE 32
#define EEPROM_TIMEOUT_MS 20

// The write cycle ends when the EEPROM acknowledges its address again. The
// trials of HAL_I2C_IsDeviceReady follow each other without a delay (a trial
// takes about 0.1 ms at 100 kHz), so the trials are made here, by time.
static bool wait_write_cycle(void) {
    uint32_t start = HAL_GetTick();
    for (;;) {
        if (HAL_I2C_IsDeviceReady(&hi2c1, EEPROM_I2C_ADDRESS, 1, EEPROM_TIMEOUT_MS) == HAL_OK) {
            return true;
        }
        if (HAL_GetTick() - start >= EEPROM_TIMEOUT_MS) {
            return false;
        }
        HAL_Delay(1);
    }
}

bool hw_eeprom_read(uint16_t address, void *data, uint16_t size) {
    if ((uint32_t)address + size > HW_EEPROM_SIZE) {
        return false;
    }
    return HAL_I2C_Mem_Read(&hi2c1, EEPROM_I2C_ADDRESS, address, I2C_MEMADD_SIZE_16BIT, (uint8_t *)data, size, EEPROM_TIMEOUT_MS + size) == HAL_OK;
}

bool hw_eeprom_write(uint16_t address, const void *data, uint16_t size) {
    if ((uint32_t)address + size > HW_EEPROM_SIZE) {
        return false;
    }

    const uint8_t *p = (const uint8_t *)data;
    while (size > 0) {
        // a write can't cross a page boundary
        uint16_t chunk = EEPROM_PAGE_SIZE - (address % EEPROM_PAGE_SIZE);
        if (chunk > size) {
            chunk = size;
        }

        if (HAL_I2C_Mem_Write(&hi2c1, EEPROM_I2C_ADDRESS, address, I2C_MEMADD_SIZE_16BIT, (uint8_t *)p, chunk, EEPROM_TIMEOUT_MS) != HAL_OK) {
            return false;
        }
        if (!wait_write_cycle()) {
            return false;
        }

        address += chunk;
        p += chunk;
        size -= chunk;
    }

    return true;
}
