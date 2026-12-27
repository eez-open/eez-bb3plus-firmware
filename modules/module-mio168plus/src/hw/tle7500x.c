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

////////////////////////////////////////////////////////////////////////////////
// SPIDER+ switch TLE7500x on SPI4: the high-side switch TLE75008 of the
// digital outputs (dout.c) and the relay driver TLE75004 of the AFE3
// (afe3/relay.c), the same protocol as TLE75008 in
// eez-bb3plus-sysmcu-firmware. SPI mode 1, 16-bit frames sent as two bytes,
// MSB first: 2-bit command (10 - write, 01 - read), ADDR0 (4 bits), ADDR1 (2
// bits), data (8 bits).

#define CLK_PHASE SPI_PHASE_2EDGE

#define CMD_WRITE_OUT  0x80 // write(10) + ADDR0(0000) + ADDR1(00)
#define CMD_WRITE_HWCR 0x8C // write(10) + ADDR0(0011) + ADDR1(00)
#define CMD_READ_INST  0x46 // read(01) + ADDR0(0001) + ADDR1(10)
// second byte of the read INST command, as in eez-bb3plus-sysmcu-firmware
#define CMD_READ_INST_DATA 0x02

// HWCR.RST: reset all registers to default (all outputs off), self clearing
#define HWCR_RST 0x40

// Register content response to the read INST command: 10 + echoed address
#define RESPONSE_INST 0x86

static HAL_StatusTypeDef transfer(uint8_t cs_code, uint8_t cmd, uint8_t data, uint8_t *rx) {
    uint8_t tx[] = { cmd, data };
    return spi4_transfer(cs_code, CLK_PHASE, tx, rx, sizeof(tx));
}

bool tle7500x_init(uint8_t cs_code) {
    if (transfer(cs_code, CMD_WRITE_HWCR, HWCR_RST, NULL) != HAL_OK) {
        return false;
    }

    return tle7500x_check(cs_code);
}

bool tle7500x_check(uint8_t cs_code) {
    // The response to a read comes with the next frame, so the read INST command is
    // sent twice, and the function generator interrupt can't write the outputs in
    // between.
    uint8_t rx[2] = { 0 };
    hw_io_lock();
    bool ok = transfer(cs_code, CMD_READ_INST, CMD_READ_INST_DATA, NULL) == HAL_OK &&
        transfer(cs_code, CMD_READ_INST, CMD_READ_INST_DATA, rx) == HAL_OK;
    hw_io_unlock();
    return ok && rx[0] == RESPONSE_INST;
}

bool tle7500x_write_outputs(uint8_t cs_code, uint8_t outputs) {
    return transfer(cs_code, CMD_WRITE_OUT, outputs, NULL) == HAL_OK;
}
