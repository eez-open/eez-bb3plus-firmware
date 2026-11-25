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

#ifndef MODULE_H
#define MODULE_H

// The main header of the DCP405+ firmware, the part of the firmware and of the
// simulator (src/). The other files get the module runtime (bb3-module.h) and
// its options through this header. It has no HAL: what only the board has (the
// HAL handles, the drivers, the links with BB3+) is in hw/board.h, and the code
// in src/ reaches the hardware through the functions of hw.h.
//
// DCP405_SIMULATOR: built as a dynamic library for the BB3+ simulator
// (simulator/CMakeLists.txt): src/ without src/hw/.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// sampled fields u.mon and i.mon (streams.c)
#define DCP405_NUM_STREAMS 2
// DCP405+ has one module channel (the power channel)
#define DCP405_NUM_CHANNELS 1
#define CHANNEL_POWER 0

// module runtime and generated module fields
#include <bb3-module.h>
#include "module_fields.h"

// Takes one line of a DIAGnostic query (cal_diag_lines, hw_diag_..._lines).
typedef void (*diag_line_t)(void *ctx, const char *text);

////////////////////////////////////////////////////////////////////////////////
// module.c: the module as the board and the simulator start and run it

// Once at the start: the runtime (protocol_init) and the channel (channel_init).
// The board calls it after its drivers and before its links (board_init), the
// simulator from the init of the module library. Returns false if the runtime
// refused its configuration (bb3_init).
bool module_init(void);

// From the main loop: the pending SCPI command, the trigger start and the
// channel.
void module_tick(void);

////////////////////////////////////////////////////////////////////////////////
// protocol.c

// Comm protocol with BB3+ (bb3-module.h): the frames received over a link go
// to bb3_link_on_frame_received, the frames to send are built by bb3_link_build_frame.
// Called by module_init: the runtime (bb3_init), the sample streams
// (streams_init) and the trigger (trigger_init), before the links are used.
// Returns false if the runtime refused its configuration (bb3_init).
bool protocol_init(void);

////////////////////////////////////////////////////////////////////////////////
// dac_output.c

// Period of dac_tick(), the ramps and waveforms are computed in these steps.
#define DAC_TICK_PERIOD_SEC (200.0e-6f)

// The DAC values the outputs should have in this tick, then the ramps and the
// waveforms advance by one tick. What the DACs output is set with the hw_...
// functions in hw.h.
void dac_compute_values(uint16_t *u_dac, uint16_t *i_dac);
// The DAC value of the resource (CH_RESOURCE_...) in this tick, nothing
// advances
uint16_t dac_get_value(uint8_t resource);

#endif // MODULE_H
