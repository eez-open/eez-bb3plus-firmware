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
#include "../readings.h"

////////////////////////////////////////////////////////////////////////////////
// IO expander PCAL9714 IOEXP1 (pcal9714.c): the digital inputs on port 0,
// the DIN settings, the sensor bias and the AFE identification on port 1

#define DIN_IOEXP_CS_CODE 0b110

// Port 0 inputs: P0_0 .. P0_7 - DIN1 .. DIN8
#define INPUTS_MASK 0xFF

// Port 1: P1_0 SLOW_DIN, P1_1 LEVEL_DIN, P1_2 BIAS_EN outputs, the rest
// (P1_3 AFE_ID0, P1_4 AFE_ID1, P1_5 DAC_ALARM) inputs
#define PORT_1_CONF ((uint8_t)~IOEXP1_OUTPUTS_MASK)

static uint8_t port1_outputs;

static bool write_reg(uint8_t reg, uint8_t value) {
    return pcal9714_write_reg(DIN_IOEXP_CS_CODE, reg, value);
}

static bool read_reg(uint8_t reg, uint8_t *value) {
    return pcal9714_read_reg(DIN_IOEXP_CS_CODE, reg, value);
}

bool din_init(void) {
    // all port 0 pins inputs (power-up default, set again in case the IOEXP
    // wasn't reset)
    if (!write_reg(PCAL9714_REG_CONF_PORT_0, INPUTS_MASK)) {
        return false;
    }

    // port 1 outputs register is all ones after power-up, so it is set
    // before the pins are switched from inputs to outputs
    if (!write_reg(PCAL9714_REG_OUTPUT_PORT_1, port1_outputs) || !write_reg(PCAL9714_REG_CONF_PORT_1, PORT_1_CONF)) {
        return false;
    }

    // verify that the IOEXP is there
    uint8_t value;
    bool result = read_reg(PCAL9714_REG_CONF_PORT_0, &value);
    return result && value == INPUTS_MASK;
}

bool din_check(uint16_t *conf) {
    return pcal9714_check_conf(DIN_IOEXP_CS_CODE, INPUTS_MASK, PORT_1_CONF, conf);
}

bool hw_din_read(uint8_t *state) {
    if (adc_is_started()) {
        // read at the end of each window (readings.c), a read on SPI4 here
        // would cost ADC readings
        *state = readings_get_din();
        return true;
    }
    return read_reg(PCAL9714_REG_INPUT_PORT_0, state);
}

bool din_read_unlocked(uint8_t *state) {
    return pcal9714_read_reg_unlocked(DIN_IOEXP_CS_CODE, PCAL9714_REG_INPUT_PORT_0, state);
}

bool hw_ioexp1_set_outputs(uint8_t outputs) {
    outputs &= IOEXP1_OUTPUTS_MASK;
    if (!write_reg(PCAL9714_REG_OUTPUT_PORT_1, outputs)) {
        return false;
    }
    port1_outputs = outputs;
    return true;
}

bool hw_ioexp1_set_output(uint8_t output, bool on) {
    uint8_t outputs = hw_ioexp1_get_outputs();
    uint8_t new_outputs = on ? (uint8_t)(outputs | output) : (uint8_t)(outputs & ~output);
    return new_outputs == outputs || hw_ioexp1_set_outputs(new_outputs);
}

bool hw_ioexp1_get_output(uint8_t output) {
    return (hw_ioexp1_get_outputs() & output) != 0;
}

uint8_t hw_ioexp1_get_outputs(void) {
    return port1_outputs;
}

bool hw_ioexp1_read_inputs(uint8_t *inputs) {
    return read_reg(PCAL9714_REG_INPUT_PORT_1, inputs);
}
