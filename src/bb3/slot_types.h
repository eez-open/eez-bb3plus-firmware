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

namespace eez {

// Simulator only: module types selected for the slots are stored in the text
// file slot_types.txt in the root of the storage. They are read at the start,
// changeSlotModule (module/module-slot-change.h) changes them while BB3+ runs.
// One line per slot:
//
//   slot1=<module type>
//   slot2=<module type>
//   ...
//
// The module type is the one of the module metadata, written in hexadecimal
// (e.g. slot1=0x999A), a decimal number is read too. Module type without module
// library, e.g. 0x0001 (MODULE_TYPE_UNKNOWN), is a module without firmware.
// Resync reads the type again, so such a module gets the firmware without a
// restart: change the type and press Resync.

// Reads module type of the slot, returns false if it is not stored.
bool readSlotModuleType(uint8_t slotIndex, uint16_t &moduleType);

// Stores module type of the slot, other slots are not changed.
bool writeSlotModuleType(uint8_t slotIndex, uint16_t moduleType);

} // namespace eez
