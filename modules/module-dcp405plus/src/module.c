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

// The module as the board and the simulator start and run it: the runtime and
// the channel. On the board board_init and board_tick (src/hw/board.c) call
// these functions between the drivers and the links, in the simulator the
// module library (src/simulator/hw_sim.c).

#include "module.h"
#include "channel.h"
#include "diag.h"

bool module_init(void) {
    // the runtime, the sample streams and the trigger
    if (!protocol_init()) {
        return false;
    }

    diag_init();

    // the channel, with the *RST settings
    channel_init();

    return true;
}

void module_tick(void) {
    // trigger start after the sync pulse and the pending SCPI command
    bb3_tick();

    channel_tick();

    diag_tick();
}
