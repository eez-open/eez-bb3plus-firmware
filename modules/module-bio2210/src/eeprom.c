/*
 * EEZ DIB BIO2210 firmware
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

#include <string.h>

#include "eeprom.h"

// the page write takes up to 5 ms, the EEPROM doesn't answer meanwhile
#define WRITE_TIMEOUT_MS 10
#define NUM_TRIES 3

static hw_i2c_result_t result;
static bool write_failed;

static bool transfer(const uint8_t *tx, uint16_t tx_size, uint8_t *rx, uint16_t rx_size) {
    for (int i = 0; i < NUM_TRIES; i++) {
        result = hw_i2c_transfer(EEPROM_ADDRESS, tx, tx_size, rx, rx_size);
        if (result == HW_I2C_OK) {
            return true;
        }
    }
    return false;
}

bool eeprom_read(uint16_t address, void *data, uint16_t size) {
    uint8_t *p = (uint8_t *)data;
    while (size > 0) {
        uint8_t tx[2] = { (uint8_t)(address >> 8), (uint8_t)address };
        uint16_t part = size < HW_I2C_MAX_SIZE ? size : HW_I2C_MAX_SIZE;
        if (!transfer(tx, sizeof(tx), p, part)) {
            return false;
        }
        address += part;
        p += part;
        size -= part;
    }
    return true;
}

static bool wait_page_write(void) {
    uint32_t start = hw_tick_ms();
    do {
        result = hw_i2c_transfer(EEPROM_ADDRESS, NULL, 0, NULL, 0);
        if (result == HW_I2C_OK) {
            return true;
        }
    } while (result == HW_I2C_NO_ANSWER && hw_tick_ms() - start <= WRITE_TIMEOUT_MS);
    return false;
}

static bool write_page(const uint8_t *tx, uint16_t tx_size) {
    for (int i = 0; i < NUM_TRIES; i++) {
        hw_i2c_result_t write_result = hw_i2c_transfer(EEPROM_ADDRESS, tx, tx_size, NULL, 0);
        // Also after a transfer that failed: the EEPROM may be writing the bytes it
        // got before
        bool written = wait_page_write();
        if (write_result == HW_I2C_OK) {
            return written;
        }
        result = write_result;
    }
    return false;
}

bool eeprom_write(uint16_t address, const void *data, uint16_t size) {
    const uint8_t *p = (const uint8_t *)data;
    while (size > 0) {
        uint16_t part = EEPROM_PAGE_SIZE - address % EEPROM_PAGE_SIZE;
        if (part > size) {
            part = size;
        }
        uint8_t tx[2 + EEPROM_PAGE_SIZE];
        tx[0] = (uint8_t)(address >> 8);
        tx[1] = (uint8_t)address;
        memcpy(tx + 2, p, part);
        if (!write_page(tx, 2 + part)) {
            return false;
        }
        address += part;
        p += part;
        size -= part;
    }
    return true;
}

bool eeprom_check(bool write_test) {
    write_failed = false;

    uint8_t page[EEPROM_PAGE_SIZE];
    if (!eeprom_read(EEPROM_TEST_PAGE, page, sizeof(page))) {
        return false;
    }
    if (!write_test) {
        return true;
    }

    // the inverted page is different in every bit
    for (uint8_t i = 0; i < sizeof(page); i++) {
        page[i] = (uint8_t)~page[i];
    }
    uint8_t read_back[EEPROM_PAGE_SIZE];
    if (!eeprom_write(EEPROM_TEST_PAGE, page, sizeof(page)) || !eeprom_read(EEPROM_TEST_PAGE, read_back, sizeof(read_back))) {
        return false;
    }
    write_failed = memcmp(page, read_back, sizeof(page)) != 0;
    return !write_failed;
}

hw_i2c_result_t eeprom_get_result(void) {
    return result;
}

bool eeprom_is_write_failed(void) {
    return write_failed;
}
