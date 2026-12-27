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
// IO expander PCAL9714 on SPI4, SPI mode 0: the DIN IOEXP (din.c) and the AFE3
// IOEXP (afe3/ioexp.c). The SPI slave address byte is 0100 000 R/W, the ADDR
// pin is connected to VSS.

#define ADDRESS 0x40
#define READ 0x01
#define WRITE 0x00

#define CLK_PHASE SPI_PHASE_1EDGE

bool pcal9714_write_reg(uint8_t cs_code, uint8_t reg, uint8_t value) {
    uint8_t tx[] = { ADDRESS | WRITE, reg, value };
    return spi4_transfer(cs_code, CLK_PHASE, tx, NULL, sizeof(tx)) == HAL_OK;
}

bool pcal9714_read_reg(uint8_t cs_code, uint8_t reg, uint8_t *value) {
    uint8_t tx[] = { ADDRESS | READ, reg, 0 };
    uint8_t rx[sizeof(tx)];
    if (spi4_transfer(cs_code, CLK_PHASE, tx, rx, sizeof(tx)) != HAL_OK) {
        return false;
    }
    *value = rx[2];
    return true;
}

bool pcal9714_read_reg_unlocked(uint8_t cs_code, uint8_t reg, uint8_t *value) {
    uint8_t tx[] = { ADDRESS | READ, reg, 0 };
    uint8_t rx[sizeof(tx)];
    if (spi4_transfer_unlocked(cs_code, CLK_PHASE, tx, rx, sizeof(tx)) != HAL_OK) {
        return false;
    }
    *value = rx[2];
    return true;
}

bool pcal9714_check_conf(uint8_t cs_code, uint8_t port_0, uint8_t port_1, uint16_t *conf) {
    uint8_t conf_0;
    uint8_t conf_1;
    if (!pcal9714_read_reg(cs_code, PCAL9714_REG_CONF_PORT_0, &conf_0) || !pcal9714_read_reg(cs_code, PCAL9714_REG_CONF_PORT_1, &conf_1)) {
        *conf = 0;
        return false;
    }
    *conf = (uint16_t)(conf_0 << 8) | (conf_1 & PCAL9714_PORT_1_MASK);
    return conf_0 == port_0 && ((conf_1 ^ port_1) & PCAL9714_PORT_1_MASK) == 0;
}
