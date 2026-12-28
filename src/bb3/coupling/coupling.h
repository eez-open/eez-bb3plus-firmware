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

#include <mutex>

#include <bb3/module/module.h>

// Coupling (INSTrument:COUPle:TRACking): the relays of the mainboard connect
// the outputs of the power modules in slots 1, 2 and 4 (coupling_relays.h).
//
//  - common ground: the output negatives of the modules in slots 1, 2 and 4
//  - split rails: CH1 Out- to CH2 Out+ (slots 1 and 2), a +/- supply
//  - parallel (CH1 + CH2 or CH1 + CH3) and series (CH1 + CH2): the module in
//    slot 1 is the leader, the coupled channel, the other one the follower,
//    which the leader drives through the coupling fields
//    (BB3_FIELD_FLAG_COUPLING_FROM_...): BB3+ copies them between the two
//    (module.cpp), and a sync requested by one of them goes to both, so both
//    apply a change at the same pulse
//
// The modules declare the types they support in their metadata
// (BB3_COUPLING_FLAG_...). The channels stay independent in common ground. In
// split rails they have their own settings, but the outputs are both on or both
// off: a load with a +/- supply must not get only one of them.
//
//  - OUTPut[:STATe] for one of them, from any source, goes to both, at one sync
//    pulse. If one is refused (e.g. a tripped protection), both are off
//    (addSplitRailsChannels, SplitRailsSwitch)
//  - a run that the trigger starts in one of them switches the other one at the
//    same pulse (modules::triggerModules)
//  - an output that its module switches off (a protection, the end of a list, an
//    abort) takes the other one with it (tick)
//
// The switching is a state machine in the control thread (tick): BB3+ sends
// the modules their coupling role (BB3_RECORD_TAG_COUPLING), each module
// switches its outputs off and confirms the role, and after the sync pulse that
// latches the outputs off BB3+ switches the relays (platform.h: SYSMCU, the
// simulated board in the simulator). Uncoupling releases the relays first,
// then sets the roles NONE. *RST, power down, a profile recall and a module that
// fails uncouple too.

namespace eez {
namespace coupling {

enum Type {
    TYPE_NONE,
    TYPE_COMMON_GROUND,
    TYPE_SPLIT_RAILS,
    TYPE_PARALLEL, // CH1 + CH2 (PAR1_2)
    TYPE_PARALLEL_1_3, // CH1 + CH3
    TYPE_SERIES
};

// the coupling in effect
Type getType();

// the slot is in the coupling in effect
bool isSlotCoupled(int slotIndex);

// the coupling of this type can't be made without a power module in the slot
bool isSlotNeeded(Type type, int slotIndex);

// the outputs are connected in parallel
bool isParallel(Type type);

// The power channels of the split rails in effect, bit n - 1 for CHn, 0 if there
// are none.
uint32_t getSplitRailsChannels();

// The power channels that a command with this pattern goes to when it is sent to
// powerChannels: OUTPut[:STATe] for one of the split rails goes to both.
uint32_t addSplitRailsChannels(const char *commandPattern, uint32_t powerChannels);

// While it is held, nothing else switches the outputs of split rails and they are not
// checked (tick), so they can be different for a moment. Not in the control thread.
std::unique_lock<std::recursive_mutex> lockSplitRails();

// Exists while a command with this pattern is sent to powerChannels, the ones
// that addSplitRailsChannels gave. Switches both split rails at one sync pulse: when it
// ends after only one of them took the command, both are switched off, at that same
// pulse. Does nothing for another command or other channels. Not in the control
// thread.
class SplitRailsSwitch {
public:
    SplitRailsSwitch(const char *commandPattern, uint32_t powerChannels);
    ~SplitRailsSwitch();

    // the command was sent to these channels
    void onSent(uint32_t powerChannels, bool isSucceeded);

private:
    uint32_t splitRailsChannels = 0;
    uint32_t sentChannels = 0;
    uint32_t succeededChannels = 0;
    std::unique_lock<std::recursive_mutex> lock;
};

// The coupling can be made now: 0 or the SCPI error. Checks everything before
// anything changes: the board has the relays, the slots that the relays connect
// have power modules that are OK and support the type.
int check(Type type);

// Couples (TYPE_NONE uncouples), waits until it is done: 0 or the SCPI error,
// on an error everything is uncoupled. Not from the control thread.
int setType(Type type);

// The coupling of a profile, switched in the background, uncoupled if it
// can't be made now. onSwitched is called from the control thread when the
// coupling is made (not when it was already in effect), e.g. to send the
// leader the fields of the profile again (becoming the leader resets the
// module). Any thread.
void restoreType(Type type, void (*onSwitched)() = nullptr);

// the module in the slot is the follower in a coupling of this type, by the
// slots of the type (the follower of a pair is slot 2, slot 4 for PAR1_3)
bool isFollowerSlotOfType(Type type, int slotIndex);

// *RST and power down: uncoupled in the background. Any thread.
void reset();

// Waits until the requests made so far are switched (e.g. *RST and *RCL
// return when it is done). Not from the control thread.
void waitUntilSwitched();

// Control thread, every tick.
void tick();

// A power channel reports over-temperature: the outputs of the other coupled
// channels go off too.
void onChannelOverTemperature(int powerChannelIndex);

// The slot of the other module of the leader and follower pair, -1 if the
// module in the slot has no such role. The roles count from the moment they
// are sent to the modules.
int getPartnerSlot(int slotIndex);

// Adds the partners of the slots (the sync of a module of a pair goes to both).
void addPartnerSlots(bool *slots);

// The module in the slot is the follower of a series or parallel coupling:
// its slot view is "Coupled with CHn" (module-gui), it has no function
// generator and data logging resources, its lists are the leader's (halved).
bool isFollower(int slotIndex);

// The list of the follower's power channel: the leader's power channel and the
// scales of the voltage and the current list (series halves the voltage,
// parallel the current), false if the module in the slot is no follower.
bool getFollowerList(int slotIndex, int &leaderPowerChannelIndex, float &uScale, float &iScale);

// A command for a channel of the module in the slot (SCPI_COMMAND_FLAG_...
// of its metadata): 0, or 312 for a command that changes the follower of a pair
// (marked for the tracking group) and one that is refused while tracked
// (calibration, remote programming, current range) in the leader or the
// follower.
int checkCommand(int slotIndex, uint16_t commandFlags);

// The calibration of the module in the slot (the CALibration commands, the
// calibration pages): 0, 312 while the slot is in any coupling (as BB3), 313
// while a power channel of it is tracked.
int checkCalibration(int slotIndex);

// A module page sets the field: false if it is refused (the error is shown),
// by the same rules, with the tracking roles of the fields, or if it is the output
// of split rails, which is switched here, with the other one.
bool onSetModuleField(Module *module, int fieldIndex, const Value &value);

} // namespace coupling
} // namespace eez
