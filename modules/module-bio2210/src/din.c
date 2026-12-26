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

#include <stdio.h>

#include "din.h"
#include "hw.h"

// the voltage is gone when the clamps don't conduct for so long
#define OVER_VOLTAGE_HOLD_MS 1000

static volatile uint8_t enabled;
static volatile bool tripped;
static uint8_t tripped_pins;

static uint32_t read_ms;
// The last 16 readings of the detector, one per ms, bit 0 the newest. The protection
// trips when the clamps conduct in two of them: a voltage that is there only a part of
// the time (AC, pulses) also trips it, a single spike doesn't.
static uint16_t clamped_readings;
// the inputs that were high in all of the readings with the clamps on
static uint8_t clamped_pins;

static bool over_voltage;
static uint32_t over_voltage_ms;

void din_init(void) {
    tripped = false;
    tripped_pins = 0;
    clamped_readings = 0;
    over_voltage = false;
    read_ms = hw_tick_ms();
    enabled = DIN_ALL;
}

void din_reset(void) {
    enabled = DIN_ALL;
    din_clear_protection();
}

void din_set_enabled(uint8_t pins) {
    enabled = pins;
}

uint8_t din_get_enabled(void) {
    return enabled;
}

uint8_t din_mask(uint8_t state) {
    return tripped ? 0 : state & enabled;
}

uint8_t din_read(void) {
    return din_mask(hw_din_read());
}

////////////////////////////////////////////////////////////////////////////////
// Over-voltage protection

static void trip(void) {
    tripped = true;
    tripped_pins = clamped_pins;

    char text[BB3_STATUS_EVENT_TEXT_MAX_LENGTH + 1];
    if (tripped_pins && (tripped_pins & (tripped_pins - 1)) == 0) {
        unsigned pin = 1;
        while (!(tripped_pins & (1 << (pin - 1)))) {
            pin++;
        }
        snprintf(text, sizeof(text), "over-voltage (DIN%u), blocked", pin);
    } else {
        snprintf(text, sizeof(text), "over-voltage, inputs blocked");
    }
    bb3_status_push_event(BB3_EVENT_TYPE_FAULT, CHANNEL_DIN, text);
    bb3_status_set_ques(CHANNEL_DIN, BB3_QUES_OVP, true);
}

void din_tick(void) {
    uint32_t now = hw_tick_ms();
    if (now == read_ms) {
        return;
    }
    read_ms = now;

    uint8_t pins = hw_din_read();
    bool clamped = hw_is_clamped();

    if (clamped) {
        clamped_pins = clamped_readings ? clamped_pins & pins : pins;
        over_voltage = true;
        over_voltage_ms = now;
    } else if (over_voltage && now - over_voltage_ms >= OVER_VOLTAGE_HOLD_MS) {
        over_voltage = false;
    }
    clamped_readings = (uint16_t)(clamped_readings << 1 | clamped);

    bool more_than_one = (clamped_readings & (clamped_readings - 1)) != 0;
    if (!tripped && more_than_one) {
        trip();
    }
}

bool din_is_over_voltage(void) {
    return over_voltage;
}

bool din_is_tripped(void) {
    return tripped;
}

uint8_t din_get_tripped_pins(void) {
    return tripped_pins;
}

bool din_clear_protection(void) {
    if (!tripped) {
        return true;
    }
    if (over_voltage) {
        return false;
    }
    tripped = false;
    tripped_pins = 0;
    // what the UART received from the blocked pin
    uint8_t data[16];
    while (hw_uart_read(data, sizeof(data))) {
    }
    bb3_status_set_ques(CHANNEL_DIN, BB3_QUES_OVP, false);
    return true;
}
