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
#include <eez-bb3plus-sysmcu-firmware/src/buzzer.h>

#include <bb3/module/module.h>
#include <bb3/platform/simulator/load.h>

// The simulated mainboard: the power outputs of the slots with the coupling
// relays, the AC power of the modules, the ~DIB_FAULT line and the buzzer. The module libraries get it as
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

// The loads on the terminals of the slots. A load stays when another module is put in
// the slot. The selected type, the parameters of all the types and whether the load is
// connected are kept for the next start (loads_file.h); a slot has a resistor of 10 ohm
// until its load is changed.

// The module in the slot has a power stage.
bool hasPowerOutput(int slotIndex);

struct LoadState {
    int type; // LoadType
    bool isConnected;
    // the parameters of the type (getLoadTypeInfo)
    int numParams;
    float params[MAX_LOAD_PARAMS];
    bool isParamUsed[MAX_LOAD_PARAMS];
    // on the load, after the lead resistance
    float voltage;
    float current;
    int numValues;
    LoadValue values[MAX_LOAD_VALUES];
};
void getLoadState(int slotIndex, LoadState &state);

// The new load starts from its initial state, with the parameters it had.
void setLoadType(int slotIndex, int type);
// Returns false if the value is out of range, or if the load is not of the type.
bool setLoadParam(int slotIndex, int type, int index, float value);
void setLoadConnected(int slotIndex, bool isConnected);
// Back to the initial state: a capacitor at its initial voltage, a motor stopped, ...
void resetLoad(int slotIndex);

// For loads_file.cpp: puts the load in the slot, and copies the loads if they are changed
// (the state doesn't count) since the last call.
void setLoad(int slotIndex, const Load &load);
bool takeChangedLoads(Load loads[NUM_SLOTS]);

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

// The buzzer (buzzer.h): plays the pattern with the tone of the buzzer through
// the default audio output of the PC (silent in the web simulator); a new
// pattern stops the one that plays.
void playBuzzer(const uint16_t pattern[BUZZER_PATTERN_SIZE]);
// The patterns played since the start, and the last one (SIMUlator:BUZZer?).
uint32_t getBuzzerPatterns(uint16_t pattern[BUZZER_PATTERN_SIZE]);

} // namespace board
} // namespace simulator
} // namespace eez
