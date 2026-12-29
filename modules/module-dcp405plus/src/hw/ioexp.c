/*
 * EEZ DIB DCP405+ firmware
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
#include <stdio.h>
#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// IOEXP PCAL9722 on the SPI of io_spi.c: output ports 0 and 1, input port 2 (the
// pins are in board.h). hw.c sets the outputs and reads the inputs.

#define REG_INPUT_PORT_0     0x00
#define REG_INPUT_PORT_1     0x01
#define REG_INPUT_PORT_2     0x02

#define REG_OUTPUT_PORT_0    0x04
#define REG_OUTPUT_PORT_1    0x05
#define REG_OUTPUT_PORT_2    0x06

#define REG_CONF_PORT_0      0x0C
#define REG_CONF_PORT_1      0x0D
#define REG_CONF_PORT_2      0x0E

#define REG_INPUT_LATCH_2    0x4A

#define REG_INTERRUPT_MASK_0 0x54
#define REG_INTERRUPT_MASK_1 0x55
#define REG_INTERRUPT_MASK_2 0x56

// the IOEXP answered at the last init (analog.c): only then it is read and
// written
static bool ioexp_ok;

// the configuration registers 0..2 as written at init and as read back: SPI
// has no acknowledge, the IOEXP answered when they are the same
static uint8_t conf_written[3] = {
    0x00,  // all outputs
    0x00,  // all outputs, ioexp_init: INPUT_FUSE_ERR is an input on the boards that have it
    INPUTS // all inputs
};
static uint8_t conf_read[3];

// output ports 0 and 1 as set (at the start SET_DP low, the down programmer
// on, and both current range switches off: the output is off), and as last
// written to the IOEXP (0xFF before the first write)
static uint8_t outputs[2];
static uint8_t written_outputs[2] = { 0xFF, 0xFF };

// input port 2, read by ioexp_tick
static uint8_t inputs;

// OVP_FAULT is latched (REG_INPUT_LATCH_2): a low pulse stays in the input
// port until it is read. Every read of the input port (also the diagnostics)
// sets this, ioexp_take_ovp_fault clears it.
static bool ovp_fault_seen;

static void store_inputs(uint8_t value) {
    // The port has 6 pins. The isolator gives the level 1 without power on the isolated
    // side (r4B5; 0 on the boards before it): no input is active then.
    if ((value & ~INPUTS) != 0) {
        value = 0;
    }
    inputs = value;
    if ((value & INPUT_OVP_FAULT) == 0) {
        ovp_fault_seen = true;
    }
}

// One transfer with the IOEXP: tx[0] gets the device address with the
// read/write bit, rx gets the bytes read (NULL to write). The DAC tick (TIM6)
// is held off, it uses the same SPI.
static HAL_StatusTypeDef transfer(uint8_t *tx, uint8_t *rx, uint16_t size) {
    HAL_NVIC_DisableIRQ(TIM6_IRQn);

    io_spi_select_ioexp();

    HAL_GPIO_WritePin(IOEXP_CS_GPIO_Port, IOEXP_CS_Pin, GPIO_PIN_RESET);

    tx[0] = 0x40 | (rx ? 0x01 : 0x00);

    HAL_StatusTypeDef status = rx ?
        HAL_SPI_TransmitReceive(&IO_SPI_HANDLE, tx, rx, size, SPI_TIMEOUT) :
        HAL_SPI_Transmit(&IO_SPI_HANDLE, tx, size, SPI_TIMEOUT);

    HAL_GPIO_WritePin(IOEXP_CS_GPIO_Port, IOEXP_CS_Pin, GPIO_PIN_SET);

    if (status != HAL_OK) {
        io_spi_restart();
    }

    HAL_NVIC_EnableIRQ(TIM6_IRQn);

    return status;
}

static HAL_StatusTypeDef read_register(uint8_t reg, uint8_t *value) {
    uint8_t data[] = { 0, reg, 0x00 };
    uint8_t result[sizeof(data)] = {};
    HAL_StatusTypeDef status = transfer(data, result, sizeof(data));
    *value = result[2];
    return status;
}

static void read_inputs(void) {
    if (!ioexp_ok) {
        return;
    }

    uint8_t value;
    if (read_register(REG_INPUT_PORT_2, &value) == HAL_OK) {
        store_inputs(value);
    }
}

// Writes the output ports that changed. A failed write is tried again at the
// next ioexp_tick.
static void write_outputs(void) {
    if (!ioexp_ok) {
        return;
    }

    for (uint8_t port = 0; port < 2; port++) {
        if (written_outputs[port] != outputs[port]) {
            uint8_t data[] = { 0, (uint8_t)(REG_OUTPUT_PORT_0 + port), outputs[port] };
            if (transfer(data, NULL, sizeof(data)) == HAL_OK) {
                written_outputs[port] = outputs[port];
            }
        }
    }
}

bool ioexp_has_fuse_detection(void) {
#ifdef TYPE_ID_Pin
    // the variant Basic has it connected to the ground
    return HAL_GPIO_ReadPin(TYPE_ID_GPIO_Port, TYPE_ID_Pin) == GPIO_PIN_SET;
#else
    return false;
#endif
}

bool ioexp_is_fuse_open(void) {
    uint8_t value;
    return ioexp_ok && ioexp_has_fuse_detection() && read_register(REG_INPUT_PORT_1, &value) == HAL_OK && (value & INPUT_FUSE_ERR) != 0;
}

// one register per read, like the input port
static bool read_conf(void) {
    for (uint8_t i = 0; i < sizeof(conf_read); i++) {
        if (read_register((uint8_t)(REG_CONF_PORT_0 + i), &conf_read[i]) != HAL_OK) {
            return false;
        }
    }
    return memcmp(conf_read, conf_written, sizeof(conf_written)) == 0;
}

// At every power-up of the isolated side (analog.c), as long as the IOEXP
// doesn't answer: the output ports first, as set (after its power-up all pins
// are inputs and the output ports high), then the pins. Its configuration
// read back as written is the answer: SPI has no acknowledge, and without
// power the isolator gives the same level for every bit.
bool ioexp_init(void) {
    ioexp_ok = false;

    conf_written[1] = ioexp_has_fuse_detection() ? INPUT_FUSE_ERR : 0x00;

    uint8_t out[] = { 0, REG_OUTPUT_PORT_0, outputs[0], outputs[1] };
    if (transfer(out, NULL, sizeof(out)) != HAL_OK) {
        return false;
    }
    written_outputs[0] = outputs[0];
    written_outputs[1] = outputs[1];

    uint8_t conf[2 + sizeof(conf_written)] = { 0, REG_CONF_PORT_0 };
    memcpy(conf + 2, conf_written, sizeof(conf_written));
    if (transfer(conf, NULL, sizeof(conf)) != HAL_OK) {
        return false;
    }

    uint8_t interrupt_mask[] = {
        0,
        REG_INTERRUPT_MASK_0,
        0x00,
        0x00,
        0x00
    };
    if (transfer(interrupt_mask, NULL, sizeof(interrupt_mask)) != HAL_OK) {
        return false;
    }

    // a short OVP_FAULT pulse clears the output enable flip-flop, the poll has to see it
    uint8_t input_latch[] = { 0, REG_INPUT_LATCH_2, INPUT_OVP_FAULT };
    if (transfer(input_latch, NULL, sizeof(input_latch)) != HAL_OK) {
        return false;
    }

    if (!read_conf()) {
        return false;
    }

    ioexp_ok = true;

    read_inputs();
    write_outputs();
    return true;
}

bool ioexp_is_ok(void) {
    return ioexp_ok;
}

static uint32_t get_conf(const uint8_t conf[3]) {
    return (uint32_t)conf[0] << 16 | (uint32_t)conf[1] << 8 | conf[2];
}

bool ioexp_check(uint32_t *conf, uint32_t *written) {
    bool ok = read_conf();
    *conf = get_conf(conf_read);
    *written = get_conf(conf_written);
    return ok && ioexp_ok;
}

// The configuration as last read back, the input port (read now, also when
// the IOEXP didn't answer at init) and the output ports as last written.
void ioexp_diag_line(char *buffer, size_t size) {
    uint8_t input;
    if (read_register(REG_INPUT_PORT_2, &input) != HAL_OK) {
        input = 0;
    } else if (ioexp_ok) {
        // the read clears a latched OVP_FAULT
        store_inputs(input);
    }
    snprintf(buffer, size, "IOEXP=%s CONF=%02X%02X%02X IN=%02X OUT=%02X%02X", ioexp_ok ? "OK" : "NOT_FOUND",
        conf_read[0], conf_read[1], conf_read[2], input, written_outputs[0], written_outputs[1]);
}

void ioexp_set_outputs(uint8_t port, uint8_t mask, uint8_t bits) {
    outputs[port] = (uint8_t)((outputs[port] & ~mask) | (bits & mask));
    write_outputs();
}

uint8_t ioexp_get_inputs(void) {
    return inputs;
}

bool ioexp_take_ovp_fault(void) {
    bool seen = ovp_fault_seen;
    ovp_fault_seen = false;
    return seen;
}

void ioexp_tick(void) {
    read_inputs();
    write_outputs();
}
