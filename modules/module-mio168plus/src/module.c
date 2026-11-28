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

// The module as the board and the simulator start and run it: the inputs and
// outputs and the runtime. On the board board_init and board_tick
// (src/hw/board.c) call these functions between the drivers and the links, in
// the simulator the module library (src/simulator/hw_sim.c).

#include "module.h"
#include "afe3/ain.h"
#include "readings.h"
#include "aout.h"
#include "pwm.h"
#include "cal.h"

void module_report_init_error(bool ok, uint8_t channel, const char *text) {
    if (!ok) {
        bb3_status_push_event(BB3_EVENT_TYPE_ERROR, channel, text);
    }
}

bool module_init(void) {
    // the time base of the field sample streams, before the ranges are set
    readings_init();

    // calibration first, the outputs are set calibrated
    cal_init();

    pwm_init();

    bool aout_ok = aout_init();
    // the AFE ID is read from IOEXP1, the analog inputs are not available if
    // the AFE is missing
    bool ain_ok = ain_init();

    // the runtime, the sample streams and the function generator
    if (!protocol_init()) {
        return false;
    }

    // the devices that didn't answer, a missing AFE is not an error
    module_report_init_error(aout_ok, BB3_SCPI_NO_CHANNEL, "AOUT DACs not responding");
    module_report_init_error(ain_ok || !ain_is_afe_present(), BB3_SCPI_NO_CHANNEL, "AFE not responding");

    return true;
}

void module_tick(void) {
    // the AIN samples and the field sample streams from the ADC readings
    readings_tick();

    // trigger start after sync pulse (funcgen.c) and pending SCPI command
    bb3_tick();
}
