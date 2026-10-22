/*
 * EEZ BB3+ Application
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

#pragma once

// The platform layer: the CM5 hardware (src/cm5/platform.cpp) or the simulator
// (src/bb3/platform/simulator/platform.cpp).

#include <stdint.h>
#include <string>

namespace eez {
namespace platform {

// At the start of the boot, before the configuration is loaded. CM5: SYSMCU
// (the first frame says which slots are empty), IO expander and touch.
// Simulator: the module libraries.
void init();

// In tick() of the control thread. CM5: SYSMCU frames and the user switches.
void tick();

// The IO pins (io_pins.h: DIN1, DIN2, DOUT1, DOUT2), 1 is high. CM5: not
// connected yet (inputs read 0). Simulator: the inputs are set with
// SIMulator:PIN1/PIN2, the outputs are kept for the queries.
int readPin(int pin);
void writePin(int pin, int state);

// The folder of the BB3+ files, without a trailing separator: ~/.bb3_plus on
// CM5, ~/.bb3_plus_sim_64bit in the simulator (~/.bb3_plus_sim for a 32-bit
// build, or the folder given with --state), /data for Emscripten. The storage
// is its folder "storage" (storage.h).
std::string getDataFolderPath();

// The TCP ports of the push protocol and the flow debugger: PUSH_PORT
// (push_protocol.h) and DEBUGGER_TCP_PORT (ethernet.h). The simulator changes
// them with --push-port and --debugger-port.
uint16_t getPushPort();
uint16_t getDebuggerPort();

// True if the TCP servers (SCPI, push, flow debugger) listen only on
// 127.0.0.1 (simulator --localhost), else they listen on all interfaces.
bool isLocalhostOnly();

// The coupling relays of the mainboard (COUPLING_RELAY_* of
// coupling/coupling_relays.h), for the coupling service (coupling.h), from
// the control thread. CM5: SYSMCU switches them, through "all off" with a dead
// time, and refuses the forbidden combinations; simulator: the simulated
// board does the same.
// The board can switch them (false: e.g. SYSMCU firmware without the relay
// driver).
bool hasCouplingRelays();
// COUPLING_BOARD_* flags of the board, e.g. the swapped K3C contacts.
uint8_t getCouplingBoardFlags();
// The combination to switch to, switched in the background.
void requestCouplingRelays(uint8_t relays);
// The switched combination, false while switching or before the requested
// combination is switched.
bool getCouplingRelays(uint8_t &relays);

} // namespace platform
} // namespace eez
