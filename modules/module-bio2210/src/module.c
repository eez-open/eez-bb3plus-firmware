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

// The module as the board and the simulator start and run it: the inputs and
// outputs and the runtime. On the board board_init and board_tick
// (src/hw/board.c) call these functions between the drivers and the links, in
// the simulator the module library (src/simulator/hw_sim.c).

#include "module.h"
#include "hw.h"
#include "ain.h"
#include "aout.h"
#include "cal.h"
#include "diag.h"
#include "din.h"
#include "funcgen.h"
#include "ioexp.h"
#include "pins.h"
#include "pwm.h"
#include "readings.h"
#include "serial.h"
#include "streams.h"

bool module_init(void) {
    // the outputs off first: the pins low, the switches and +VIO by the I/O
    // expander, which also needs the I2C clock of serial_init
    pins_init();
    serial_init();
    ioexp_init();
    pwm_init();

    // the EEPROM, then the inputs and outputs with their calibration
    diag_init();
    cal_init();
    readings_init();
    din_init();
    ain_init();
    aout_init();

    // the runtime, the sample streams and the function generator
    if (!protocol_init()) {
        return false;
    }

    ain_start();
    return true;
}

void module_tick(void) {
    // the new readings, then the averages of the analog inputs from them
    hw_adc_tick();
    readings_tick();
    ain_tick();

    din_tick();
    funcgen_tick();
    ioexp_tick();
    diag_tick();

    // trigger start after sync pulse (funcgen.c) and pending SCPI command
    bb3_tick();
}
