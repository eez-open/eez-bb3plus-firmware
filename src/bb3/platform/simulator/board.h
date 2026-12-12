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

#include <stdint.h>

#include <bb3-module-library.h>
#include <eez-bb3plus-sysmcu-firmware/src/coupling_relays.h>
#include <eez-bb3plus-sysmcu-firmware/src/ac_power.h>

// The simulated mainboard: the power outputs of the slots with the coupling
// relays, the AC power of the modules and the ~DIB_FAULT line. The module libraries get it as
// bb3_sim_board_t (module-bridge-local.cpp); the power stages of the modules,
// the loads on the terminals and the relays make one circuit, solved for the
// voltage and current of each power stage.
//
// Slots 1, 2 and 4 have the power connectors that the coupling relays
// connect (CH1, CH2, CH3 of the relay nets, coupling_relays.h); a power
// module in slot 3 or 5 has its output with its load only.

namespace eez {
namespace simulator {
namespace board {

// for the module libraries
const bb3_sim_board_t *get();

// A new module instance in the slot: it has no power stage until it sets one.
void resetSlot(int slotIndex);

// The coupling relays (COUPLING_RELAY_* bits). The switching takes
// COUPLING_RELAYS_DEAD_TIME_MS + COUPLING_RELAYS_SETTLE_MS (coupling_relays.c).
coupling_relays_check_t requestRelays(uint8_t combination);
uint8_t getRelays(); // energized now
bool isSwitchingRelays();

// The AC power of the modules, switched with the timing of SYSMCU
// (ac_power.h). The simulated modules have their power without it.
void requestAcPower(bool on);
bool isAcPowerOn(); // switched on, the sequence is done
bool isSwitchingAcPower();

// ~DIB_FAULT pulled low by the test (SIMUlator:DIBFault), as if by a module.
void setTestDibFault(bool pullLow);
bool isDibFaultLow();

} // namespace board
} // namespace simulator
} // namespace eez
