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

#include <bb3/module/module.h>

namespace eez {
namespace modules {

// Simulator only: a module is taken out of a slot and another one is put in it
// while BB3+ runs. (The modules of the hardware are changed with the power off.)
//
// It is done in a thread of its own (changeSlot in module-slot-change.cpp):
//
//  - the trigger is aborted, the slot is uncoupled
//  - the link and the client of the module are stopped
//  - its pages, flows, SCPI commands and power channels end, the slot is empty
//  - its instance is deleted (ModuleBridge::destroy)
//  - the new module starts as at boot (Module::boot), from its power on state
//
// The power channels are numbered in the order of the slots, so the ones of the
// slots after this one can get other numbers (power_channels.h).

// Which module fits in which slot. The front panel has 6 places next to each other,
// each 17.75 mm wide. A wide module (ModuleLibraryInfo::width 2, e.g. DCP405+) takes
// the place of its slot and the next one:
//
//   place   1   2   3   4   5   6
//   slot    1       2   3   4   5
//
// It fits only in the slots 1, 2 and 4. In the slot 2 it covers the slot 3, in the
// slot 4 the slot 5: a covered slot is empty.
static const int NUM_SLOT_PLACES = 6;
static const int SLOT_PLACES[NUM_SLOTS] = { 0, 2, 3, 4, 5 };

bool isWideModule(uint16_t moduleType);
bool fitsInSlot(int slotIndex, uint16_t moduleType);
// The slot of the wide module that covers this slot, -1 if none.
int getCoveringSlot(int slotIndex);
// It fits, the slot is not covered and the slot it would cover is empty.
bool isPlaceFree(int slotIndex, uint16_t moduleType);
// At the start, before the modules are made: the stored modules (slot_types.h) that
// don't fit are taken out.
void checkStoredSlotModules();

// The module type the slot is to have (MODULE_TYPE_NONE: empty), also after a
// restart (slot_types.h). Any thread, returns at once; the last request counts.
// The module in the slot that gets covered is taken out. False if the module
// doesn't fit in the slot or the slot is covered: nothing is changed.
bool changeSlotModule(int slotIndex, uint16_t moduleType);
// The module type of the last request, or the one the slot started with.
uint16_t getSlotModuleType(int slotIndex);
// The module of the slot is being changed.
bool isSlotChanging(int slotIndex);
// Waits until the requested changes are done, false on timeout. Not from the GUI
// or the control thread.
bool waitSlotChanges(uint32_t timeoutMs);

// GUI thread, before the flow tick and not while rendering: the part of the
// change that belongs to the GUI thread.
void tickSlotChange();

} // namespace modules
} // namespace eez
