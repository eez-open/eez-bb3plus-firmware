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

#ifndef EEPROM_H
#define EEPROM_H

////////////////////////////////////////////////////////////////////////////////
// eeprom.c - the EEPROM M24C32 (4 KB) on I2C1

#include "module.h"
#include "hw.h"

#define EEPROM_SIZE 4096
#define EEPROM_ADDRESS 0x50
// the identification page of the EEPROM has its own address
#define EEPROM_ID_PAGE_ADDRESS 0x58

// The last page is for the write test (eeprom_check).
#define EEPROM_PAGE_SIZE 32
#define EEPROM_TEST_PAGE (EEPROM_SIZE - EEPROM_PAGE_SIZE)

// Reads a byte, and with write_test also writes a pattern to the test page and
// reads it back. eeprom_get_result has the reason if it returns false.
bool eeprom_check(bool write_test);

// Return false on an I2C error. Writes are split into pages and wait for the end
// of each page write (up to 5 ms per page).
bool eeprom_read(uint16_t address, void *data, uint16_t size);
bool eeprom_write(uint16_t address, const void *data, uint16_t size);

// The result of the last transfer, and whether a written page read back
// different (eeprom_check).
hw_i2c_result_t eeprom_get_result(void);
bool eeprom_is_write_failed(void);

#endif // EEPROM_H
