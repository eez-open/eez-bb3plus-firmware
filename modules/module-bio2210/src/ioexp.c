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

#include "ioexp.h"

////////////////////////////////////////////////////////////////////////////////
// FXL6408 registers (onsemi FXL6408/D). One byte each, bit n is the pin GPIOn.

#define REG_ID 0x01         // bits 7:5 manufacturer (101), 4:2 revision, 1 reset flag, 0 reset
#define REG_DIRECTION 0x03  // 1 - output
#define REG_OUTPUT 0x05
#define REG_HIGH_Z 0x07     // 1 - the output is off
#define REG_PULL_ENABLE 0x0B
#define REG_PULL_SELECT 0x0D // 1 - up, 0 - down
#define REG_INPUT 0x0F

#define ID_MANUFACTURER_MASK 0xE0
#define ID_MANUFACTURER 0xA0
// set after a reset, cleared by reading the register
#define ID_RESET 0x02

#define SWITCH_PINS 0x7F
// +VIO: 3.3 V with the pin low, 1.8 V with the pin off (the feedback of the
// regulator IC6). The pin is never driven high, and never pulled: its bit in
// REG_OUTPUT and in REG_PULL_ENABLE is always 0.
#define VIO_PIN 0x80

#define NUM_TRIES 3
#define CHECK_INTERVAL_MS 1000
// the ID and the registers of the settings
#define NUM_CHECKS 5

static ioexp_diag_t diag;
static uint32_t last_check_ms;
static uint8_t next_check;

// the state the module wants
static uint8_t switches;
static uint8_t funcgen_mask;
static uint8_t funcgen_state;
static bool vio_3v3;
static bool inhibited;

// REG_OUTPUT as it was written the last time, and if that write still runs
static uint8_t written_output;
static bool is_writing;

////////////////////////////////////////////////////////////////////////////////
// Registers. The functions that return false set the status.

static bool transfer(const uint8_t *tx, uint16_t tx_size, uint8_t *rx, uint16_t rx_size) {
    for (int i = 0; i < NUM_TRIES; i++) {
        hw_i2c_result_t result = hw_i2c_transfer(IOEXP_ADDRESS, tx, tx_size, rx, rx_size);
        if (result == HW_I2C_OK) {
            return true;
        }
        diag.i2c = result;
        diag.num_errors++;
    }
    diag.status = IOEXP_NO_ANSWER;
    return false;
}

static bool read_register(uint8_t reg, uint8_t *value) {
    return transfer(&reg, 1, value, 1);
}

static bool check_register(uint8_t reg, uint8_t expected) {
    uint8_t value;
    if (!read_register(reg, &value)) {
        return false;
    }
    if (value != expected) {
        diag.status = IOEXP_WRONG_REGISTER;
        diag.reg = reg;
        diag.written = expected;
        diag.read = value;
        return false;
    }
    return true;
}

static bool write_register(uint8_t reg, uint8_t value) {
    uint8_t tx[2] = { reg, value };
    return transfer(tx, sizeof(tx), NULL, 0);
}

static bool write_and_check(uint8_t reg, uint8_t value) {
    return write_register(reg, value) && check_register(reg, value);
}

////////////////////////////////////////////////////////////////////////////////
// The settings from the state of the module

static uint8_t get_output(void) {
    return inhibited ? 0 : ioexp_get_output();
}

static uint8_t get_direction(void) {
    return SWITCH_PINS | (vio_3v3 ? VIO_PIN : 0);
}

static uint8_t get_high_z(void) {
    return vio_3v3 ? 0 : VIO_PIN;
}

static bool write_output(void) {
    written_output = get_output();
    return write_and_check(REG_OUTPUT, written_output);
}

// The outputs first, so that no pin gets a wrong level when it becomes an output
static bool write_settings(void) {
    return write_output() &&
        write_and_check(REG_PULL_ENABLE, 0) &&
        write_and_check(REG_HIGH_Z, get_high_z()) &&
        write_and_check(REG_DIRECTION, get_direction());
}

////////////////////////////////////////////////////////////////////////////////
// The check

static bool check_id(bool *reset) {
    uint8_t id;
    if (!read_register(REG_ID, &id)) {
        return false;
    }
    diag.id = id;
    if ((id & ID_MANUFACTURER_MASK) != ID_MANUFACTURER) {
        diag.status = IOEXP_WRONG_ID;
        return false;
    }
    *reset = (id & ID_RESET) != 0;
    return true;
}

// The switch pins as inputs with the pull-ups of the expander: a pin connected to
// the ULN2003 stays low, its input takes the pull-up current (~33 uA, 0.4 V, too
// little to switch it on). An open pin goes high.
static bool find_open_pins(void) {
    uint8_t inputs;
    if (!write_and_check(REG_PULL_SELECT, SWITCH_PINS) ||
        !write_and_check(REG_PULL_ENABLE, SWITCH_PINS) ||
        !read_register(REG_INPUT, &inputs) ||
        !write_and_check(REG_PULL_ENABLE, 0) ||
        !write_and_check(REG_PULL_SELECT, 0)
    ) {
        return false;
    }
    diag.open_pins = inputs & SWITCH_PINS;
    return true;
}

// The switch pins off (they have to be off already), then: the ID, writing and
// reading a register (REG_OUTPUT with the pins off, so nothing changes outside),
// the connections of the switch pins, the settings. The +VIO pin stays as it is.
static void check_all(void) {
    diag.status = IOEXP_OK;
    diag.id = 0;
    diag.open_pins = 0;

    bool reset;
    if (check_id(&reset) &&
        write_and_check(REG_HIGH_Z, SWITCH_PINS | get_high_z()) &&
        write_and_check(REG_DIRECTION, get_direction() & VIO_PIN) &&
        write_and_check(REG_OUTPUT, 0x55 & SWITCH_PINS) &&
        write_and_check(REG_OUTPUT, 0xAA & SWITCH_PINS) &&
        write_and_check(REG_OUTPUT, 0) &&
        find_open_pins() &&
        write_settings() &&
        diag.open_pins
    ) {
        diag.status = IOEXP_OPEN_PINS;
    }

    last_check_ms = hw_tick_ms();
}

// An expander that didn't work gets its settings again, without the check of the
// pins: it may have kept the switches on.
static void restore(void) {
    diag.status = diag.open_pins ? IOEXP_OPEN_PINS : IOEXP_OK;
    bool reset;
    if (check_id(&reset)) {
        write_settings();
    }
}

static bool is_working(void) {
    return diag.status == IOEXP_OK || diag.status == IOEXP_OPEN_PINS;
}

void ioexp_init(void) {
    memset(&diag, 0, sizeof(diag));
    next_check = 0;
    is_writing = false;
    switches = 0;
    funcgen_mask = 0;
    vio_3v3 = false;
    inhibited = false;
    check_all();
}

// One of the checks: the transfers of all of them together would be late for a change of
// the function generator.
static void check_next(void) {
    bool reset;
    switch (next_check) {
    case 0:
        if (check_id(&reset) && reset) {
            // the pins are off since then
            diag.num_resets++;
            write_settings();
        }
        break;
    case 1: check_register(REG_OUTPUT, written_output); break;
    case 2: check_register(REG_PULL_ENABLE, 0); break;
    case 3: check_register(REG_HIGH_Z, get_high_z()); break;
    default: check_register(REG_DIRECTION, get_direction()); break;
    }
    next_check = (next_check + 1) % NUM_CHECKS;
}

// A changed output is written without waiting for the bus. Returns false while the write
// runs.
static bool update_output(void) {
    if (is_writing) {
        hw_i2c_result_t result;
        if (!hw_i2c_poll_write(&result)) {
            return false;
        }
        is_writing = false;
        if (result != HW_I2C_OK) {
            diag.i2c = result;
            diag.num_errors++;
            // again, now with more tries and with the check
            write_output();
        }
    }
    if (is_working() && get_output() != written_output) {
        written_output = get_output();
        uint8_t tx[2] = { REG_OUTPUT, written_output };
        hw_i2c_start_write(IOEXP_ADDRESS, tx, sizeof(tx));
        is_writing = true;
    }
    return !is_writing;
}

void ioexp_tick(void) {
    if (!update_output()) {
        return;
    }

    if (is_working()) {
        if (hw_tick_ms() - last_check_ms >= CHECK_INTERVAL_MS / NUM_CHECKS) {
            last_check_ms = hw_tick_ms();
            check_next();
        }
    } else if (hw_tick_ms() - last_check_ms >= CHECK_INTERVAL_MS) {
        last_check_ms = hw_tick_ms();
        if (switches || funcgen_mask) {
            restore();
        } else {
            check_all();
        }
    }
}

bool ioexp_check(void) {
    if (switches || funcgen_mask) {
        return false;
    }
    check_all();
    return true;
}

void ioexp_get_diag(ioexp_diag_t *d) {
    *d = diag;
}

////////////////////////////////////////////////////////////////////////////////

bool ioexp_set_switches(uint8_t state) {
    uint8_t old_state = switches;
    switches = state & SWITCH_PINS;
    if (switches == old_state) {
        return is_working();
    }
    if (!is_working() || !write_output()) {
        switches = old_state;
        return false;
    }
    return true;
}

uint8_t ioexp_get_switches(void) {
    return switches;
}

void ioexp_set_funcgen(uint8_t mask, uint8_t state) {
    funcgen_mask = mask;
    funcgen_state = state;
}

uint8_t ioexp_get_output(void) {
    return (uint8_t)((switches & ~funcgen_mask) | (funcgen_state & funcgen_mask));
}

uint8_t ioexp_get_funcgen_mask(void) {
    return funcgen_mask;
}

bool ioexp_set_vio_3v3(bool on) {
    if (on == vio_3v3) {
        return is_working();
    }
    vio_3v3 = on;
    if (!is_working() || !write_and_check(REG_HIGH_Z, get_high_z()) || !write_and_check(REG_DIRECTION, get_direction())) {
        vio_3v3 = !on;
        return false;
    }
    return true;
}

bool ioexp_is_vio_3v3(void) {
    return vio_3v3;
}

void ioexp_set_inhibited(bool on) {
    if (on != inhibited) {
        inhibited = on;
        // if it fails the next check does it again
        write_output();
    }
}
