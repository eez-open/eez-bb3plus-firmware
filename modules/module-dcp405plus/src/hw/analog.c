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

////////////////////////////////////////////////////////////////////////////////
// The power of the isolated side. The IOEXP, the ADC, the DAC and the
// temperature sensor are behind the digital isolators, on the bias supply
// (the TPS54060 makes +VNR from DC_OUT, the rectified AC; +5V, +3V3 and -5V
// come from LDOs, schematic sheet 8), which runs from the AC power of the
// module. The MCU is on the 3.3 V of the DIB
// connector and runs without it. BB3+ switches the AC power on after the
// module has started, and off in its standby, so the parts are set up again
// whenever the power comes:
//
//   DOWN      ioexp_init every ANALOG_PROBE_MS until the IOEXP answers and
//             PWRGOOD (PWRGD of the TPS54060) is high
//   POWERING  PWRGOOD high for ANALOG_POWER_UP_MS: the power-up time of the
//             ADC, then the ADC and the DAC are set up
//   UP        until PWRGOOD is low (also read as low when the IOEXP has no
//             power)
//
// The channel sees the power good only in UP (hw_is_power_good).

#define ANALOG_PROBE_MS 10
#define ANALOG_POWER_UP_MS 50
// the next try after the ADC didn't answer with the power good
#define ANALOG_RETRY_MS 1000
// at the start the power is usually there already: the parts are set up
// before the channel starts (channel_init)
#define ANALOG_START_WAIT_MS 100

typedef enum {
    ANALOG_DOWN,
    ANALOG_POWERING,
    ANALOG_UP
} analog_state_t;

static struct {
    analog_state_t state;
    // the time of the last state change or probe, and the wait from it
    uint32_t since;
    uint32_t wait;
    // the ADC didn't answer at the last power-up
    bool failed;
    // for the diagnostics
    uint32_t power_ups;
    uint32_t failures;
} analog;

static bool pwrgood(void) {
    return (ioexp_get_inputs() & INPUT_PWRGOOD) != 0;
}

// The IOEXP is still written: the channel switches the output off at once
// (hw_is_power_good), and the IOEXP may have power still.
static void go_down(uint32_t now, uint32_t wait) {
    adc_power_down();
    analog.state = ANALOG_DOWN;
    analog.since = now;
    analog.wait = wait;
}

static void power_up(uint32_t now) {
    if (!adc_power_up()) {
        analog.failed = true;
        analog.failures++;
        go_down(now, ANALOG_RETRY_MS);
        return;
    }
    dac_init();
    analog.failed = false;
    analog.power_ups++;
    analog.state = ANALOG_UP;
    analog.since = now;
}

// From the main loop, after ioexp_tick (the inputs).
void analog_tick(void) {
    uint32_t now = HAL_GetTick();

    switch (analog.state) {
    case ANALOG_DOWN:
        if (now - analog.since < analog.wait) {
            break;
        }
        analog.since = now;
        analog.wait = ANALOG_PROBE_MS;
        if (ioexp_init() && pwrgood()) {
            analog.state = ANALOG_POWERING;
        }
        break;

    case ANALOG_POWERING:
        if (!pwrgood()) {
            go_down(now, ANALOG_PROBE_MS);
        } else if (now - analog.since >= ANALOG_POWER_UP_MS) {
            power_up(now);
        }
        break;

    case ANALOG_UP:
        if (!pwrgood()) {
            go_down(now, 0);
        }
        break;
    }
}

void analog_init(void) {
    uint32_t start = HAL_GetTick();
    go_down(start, 0);
    while (analog.state != ANALOG_UP && HAL_GetTick() - start < ANALOG_START_WAIT_MS) {
        ioexp_tick();
        analog_tick();
    }
}

bool analog_is_up(void) {
    return analog.state == ANALOG_UP;
}

bool analog_failed(void) {
    return analog.failed;
}

// ANALOG=UP|POWERING|DOWN POWER_UPS=<n> FAILED=<n>
void analog_diag_line(char *buffer, size_t size) {
    static const char *const names[] = { "DOWN", "POWERING", "UP" };
    snprintf(buffer, size, "ANALOG=%s POWER_UPS=%lu FAILED=%lu", names[analog.state],
        (unsigned long)analog.power_ups, (unsigned long)analog.failures);
}
