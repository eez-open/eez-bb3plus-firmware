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

#include "pins.h"
#include "hw.h"

static pin_user_t users[NUM_DOUT];
static uint8_t funcgen_pulses;
static bool inhibited;

static hw_pin_function_t get_function(uint8_t pin) {
    if (inhibited) {
        return HW_PIN_GPIO;
    }
    switch (users[pin]) {
    case PIN_USER_FUNCGEN: return funcgen_pulses & (1 << pin) ? HW_PIN_PULSE : HW_PIN_GPIO;
    case PIN_USER_PWM: return HW_PIN_PULSE;
    case PIN_USER_CLOCK: return HW_PIN_CLOCK;
    case PIN_USER_UART: return HW_PIN_UART;
    // the chip select is written as a digital output (dout_set_driven_pins)
    case PIN_USER_SPI: return pin == 1 || pin == 2 ? HW_PIN_SPI : HW_PIN_GPIO;
    default: return HW_PIN_GPIO;
    }
}

void pins_init(void) {
    inhibited = false;
    funcgen_pulses = 0;
    hw_dout_write(0);
    for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
        users[pin] = PIN_USER_DOUT;
        hw_pin_set_function(pin, HW_PIN_GPIO);
    }
}

bb3_scpi_error_t pins_take(uint8_t pin, pin_user_t user) {
    if (users[pin] == user) {
        return 0;
    }
    if (users[pin] != PIN_USER_DOUT) {
        return BB3_SCPI_ERROR_SETTINGS_CONFLICT;
    }
    users[pin] = user;
    hw_pin_set_function(pin, get_function(pin));
    return 0;
}

void pins_release(uint8_t pin, pin_user_t user) {
    if (users[pin] == user) {
        users[pin] = PIN_USER_DOUT;
        hw_pin_set_function(pin, HW_PIN_GPIO);
    }
}

pin_user_t pins_get_user(uint8_t pin) {
    return users[pin];
}

void pins_set_funcgen_pulses(uint8_t mask) {
    uint8_t changed = funcgen_pulses ^ mask;
    funcgen_pulses = mask;
    for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
        if (changed & (1 << pin)) {
            hw_pin_set_function(pin, get_function(pin));
        }
    }
}

uint8_t pins_get_used(void) {
    uint8_t used = 0;
    for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
        if (users[pin] != PIN_USER_DOUT && users[pin] != PIN_USER_FUNCGEN) {
            used |= 1 << pin;
        }
    }
    return used;
}

void pins_set_inhibited(bool on) {
    inhibited = on;
    for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
        hw_pin_set_function(pin, get_function(pin));
    }
}

bool pins_is_inhibited(void) {
    return inhibited;
}
