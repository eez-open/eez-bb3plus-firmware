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

#include <bb3-protocol.h>

#include <eez/core/value.h>

#include <bb3/module/module.h>

// Tracking (OUTPut:TRACk): two or more power channels, also of different
// modules, take the same settings. The group is one bit per power channel
// (CHn, bit n - 1). BB3+ does it with what the modules declare in their
// metadata (bb3-protocol.h, "Tracking" in docs/module_firmware.md):
//
//  - the tracking role of the fields (bb3_tracking_role_t): entering the group
//    sets every role to the lowest value of the group (setGroup), and a field
//    with a role set from a module page on a channel of the group is set to
//    the field with the same role of the other channels (onSetModuleField)
//  - the tracking flags of the commands: a command marked
//    SCPI_COMMAND_FLAG_TRACKING_GROUP goes to all the channels of the group,
//    one marked SCPI_COMMAND_FLAG_TRACKING_REFUSED is refused with 313
//    (bb3/scpi/dispatch.cpp)
//  - the lists (list_program.cpp) and the function generator changes
//    (function_generator.cpp) of one channel are copied to the group, the
//    lists of the group are reset when it is entered
//
// The group is cleared by *RST and restored by a profile recall.

namespace eez {
namespace tracking {

// the power channels in the group, bit n - 1 for CHn, 0 if none
uint32_t getGroup();

// the power channel is in the group
bool isTracked(int powerChannelIndex);

// any power channel of the module in the slot is in the group
bool isSlotTracked(int slotIndex);

// Sets the group: 0 or at least two power channels, all OK (else
// SCPI_ERROR_ILLEGAL_PARAMETER_VALUE). The channels that enter the group get
// the merged settings of the group, the trigger is aborted first. Returns 0
// or the SCPI error. Not from the control thread: it waits for the module
// fields.
int setGroup(uint32_t group);

// Sets the group without changing the settings (the profile recall, which
// sets the module fields itself): the power channels that are not OK are left
// out, and the group is cleared if less than two remain.
void restoreGroup(uint32_t group);

// *RST
void reset();

// The power channels get other indexes, the control thread waits
// (power_channels.cpp): the group stays, without the removed channel (cleared
// if less than two remain).
void onPowerChannelInserted(int powerChannelIndex);
void onPowerChannelRemoved(int powerChannelIndex);

// A module page sets the field: false if it is refused (a field with the role
// REFUSED or REMOTE_PROGRAMMING of a tracked channel, the error is shown),
// else the field with the same role of the other channels of the group is set
// too (the caller sets this one).
bool onSetModuleField(Module *module, int fieldIndex, const Value &value);

// The tracking role of the module field and its power channel, -1 if the field
// has no role or its channel is not a power channel.
int getFieldPowerChannel(Module *module, int fieldIndex, bb3_tracking_role_t &role);

// The module field with the role of the power channel, an undefined value if its
// module has none.
Value getRoleFieldValue(int powerChannelIndex, bb3_tracking_role_t role);

} // namespace tracking
} // namespace eez
