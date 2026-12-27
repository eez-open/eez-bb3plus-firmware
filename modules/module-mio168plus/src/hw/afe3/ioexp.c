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

#include "../board.h"

////////////////////////////////////////////////////////////////////////////////
// AFE3 IO expander PCAL9714 (pcal9714.c)

#define AFE3_IOEXP_CS_CODE 0b111

// Outputs:
//   P0_0: USEL1#3
//   P0_1: USEL20#3
//   P0_2: USEL100#3
//   P0_3: USEL#1
//   P0_4: ISEL_LOW#4
//   P0_5: ISEL_MID#4
#define OUTPUTS_MASK 0x3F

// P0_0 .. P0_5 outputs, P0_6, P0_7 and port 1 stay inputs
#define PORT_0_CONF ((uint8_t)~OUTPUTS_MASK)
#define PORT_1_CONF 0xFF

static uint8_t ioexp_outputs;

static bool write_reg(uint8_t reg, uint8_t value) {
    return pcal9714_write_reg(AFE3_IOEXP_CS_CODE, reg, value);
}

static bool read_reg(uint8_t reg, uint8_t *value) {
    return pcal9714_read_reg(AFE3_IOEXP_CS_CODE, reg, value);
}

bool hw_afe3_ioexp_init(void) {
    // By default all outputs should be zero. Outputs register is all ones
    // after power-up, so it is cleared before the pins are switched from
    // inputs (power-up default) to outputs.
    ioexp_outputs = 0;
    if (!write_reg(PCAL9714_REG_OUTPUT_PORT_0, 0)) {
        return false;
    }

    if (!write_reg(PCAL9714_REG_CONF_PORT_0, PORT_0_CONF)) {
        return false;
    }

    // verify that the IOEXP is there
    uint8_t value;
    return read_reg(PCAL9714_REG_CONF_PORT_0, &value) && value == PORT_0_CONF;
}

bool afe3_ioexp_check(uint16_t *conf) {
    return pcal9714_check_conf(AFE3_IOEXP_CS_CODE, PORT_0_CONF, PORT_1_CONF, conf);
}

bool hw_afe3_ioexp_set_outputs(uint8_t outputs) {
    outputs &= OUTPUTS_MASK;
    if (!write_reg(PCAL9714_REG_OUTPUT_PORT_0, outputs)) {
        return false;
    }
    ioexp_outputs = outputs;
    return true;
}

uint8_t hw_afe3_ioexp_get_outputs(void) {
    return ioexp_outputs;
}

bool hw_afe3_ioexp_read_diag(uint8_t *diag) {
    uint8_t value;
    if (!read_reg(PCAL9714_REG_INPUT_PORT_1, &value)) {
        return false;
    }
    *diag = value & (AFE3_IOEXP_DIAG_1 | AFE3_IOEXP_DIAG_2);
    return true;
}
