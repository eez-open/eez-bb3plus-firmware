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

#include <eez/core/unit.h>

#include <bb3-protocol.h>

#include <bb3/module/module.h>

namespace eez {

namespace modules {
struct ModuleChannel;
}

/// The SCPI mnemonics of {VOLTage|CURRent}:MODE, what the voltage or the
/// current of a channel does at the trigger, by bb3_trigger_mode_t.
static const char *const TRIGGER_MODE_MNEMONICS[] = { "FIX", "LIST", "STEP", "FUNC" };
static_assert(sizeof(TRIGGER_MODE_MNEMONICS) / sizeof(TRIGGER_MODE_MNEMONICS[0]) == BB3_TRIGGER_MODE_FUNCGEN + 1, "TRIGGER_MODE_MNEMONICS");

// Power channels are the channels of the modules (e.g. DCP405+) of the
// type POWER (BB3_CHANNEL_TYPE_POWER, SYSTem:CHANnel:CATalog?). The module
// runs the channel (settings, protections, calibration, ramps, lists, function
// generator waveforms) and defines its SCPI commands and GUI pages. BB3+
// numbers the power channels (CHn, in the order of the slots), keeps the lists
// (streamed to the module while the trigger runs), runs the trigger and the
// function generator page, puts their status in its status registers and logs
// the measured values.
//
// Everything BB3+ does with a power channel is here or in the trigger, the
// lists, the data logging and the labels (trigger.cpp, list_program.cpp,
// list_feeder.cpp, list_editor.cpp, dlog/, labels-and-colors.h). The module
// interface (module) knows the module channels only by their type and calls
// the hooks below, it has no power channel logic of its own. BB3+ controls the channel with the module SCPI
// commands (modules::ScpiClient with getChannelAddress), the state below
// is what it reads from the module in the background (module-client.h).

/// Number of the power channels.
extern int CH_NUM;

/// The SCPI mnemonics of TRIGger:EXIT:CONDition, by bb3_list_stop_t.
static const char *const TRIGGER_ON_LIST_STOP_MNEMONICS[] = { "OFF", "FIRS", "LAST", "STAN" };
static_assert(sizeof(TRIGGER_ON_LIST_STOP_MNEMONICS) / sizeof(TRIGGER_ON_LIST_STOP_MNEMONICS[0]) == BB3_LIST_STOP_STANDBY + 1, "TRIGGER_ON_LIST_STOP_MNEMONICS");

static const float RAMP_DURATION_MIN_VALUE = 0.002f;
static const float RAMP_DURATION_MAX_VALUE = 10.0f;

namespace power_channels {

////////////////////////////////////////////////////////////////////////////////
// Hooks called by the module interface (module)

/// A module channel was created (Module::start): a power channel is registered
/// (CHn, in the order of the slots) and true returned, false for the other
/// channels (and for a power channel when there is no room, CH_MAX). After the
/// boot (Resync, a module inserted in the simulator) the power channels of the
/// slots after it get other numbers, what BB3+ keeps by the number (the list,
/// the label, the tracking group ...) goes with them.
bool onChannelCreated(modules::ModuleChannel *channel);

/// The module is taken out of the slot (the simulator, module-slot-change.h):
/// its power channels are gone and the ones after them get other numbers. The
/// trigger is idle. The channel objects must stay, other threads can have them.
void onModuleRemoved(int slotIndex);

/// The status of a module channel from STATus:INSTrument:ISUMmary? (the high
/// priority thread, module-client.h): the BB3+ status registers of the
/// power channel, the protection trips and the faults. Nothing for the other
/// channels.
void onChannelStatus(modules::ModuleChannel *channel, uint16_t quesCondition, uint16_t quesEvent, uint16_t operCondition, uint16_t operEvent);

/// The lists of the power channels of the module in the trigger
/// (module-trigger.cpp, the module SCPI commands, so not from the control
/// thread): startLists after INITiate (the lists of the channels in the
/// trigger mode LIST are defined in the module and their first steps sent, 0
/// or the SCPI error and the power channel of the error in
/// errorPowerChannelIndex), runLists after *TRG (the steps are fed while the
/// module runs), stopLists at ABORt, when the module finished and before
/// INITiate.
int startLists(int slotIndex, int &errorPowerChannelIndex);
void runLists(int slotIndex);
void stopLists(int slotIndex);
/// A power channel in the trigger mode LIST has the exit condition STANDBY
/// (read by startLists): BB3+ powers down at the end of the run (trigger.cpp).
bool isListExitStandby();

/// Control thread, every tick: the AC power of the modules (on while the
/// power is up and there is a power channel, platform::setAcPower), and the
/// unit powers down when a power channel stays too hot (the module protects
/// only its channel).
void tick();

/// The temperature of the power channel measured by its module
/// (MEASure:TEMPerature?, read every second while the power is up), NAN if
/// it is not known: the module has no temperature sensor, the power is down
/// or the module doesn't answer. Any thread.
float getTemperature(int powerChannelIndex);
/// The module of the power channel has the temperature sensor (any thread).
bool hasTemperature(int powerChannelIndex);

/// A high current range of the power channel is calibrated now: its value is
/// selected (CALibration:VALue, from the calibration pages or over SCPI), so the
/// output is on, and its levels go up to FAN_CALIBRATION_CURRENT or more. Read
/// every second while the channel is calibrated. Any thread.
bool isHighCurrentCalibrated(int powerChannelIndex);

////////////////////////////////////////////////////////////////////////////////
// The power channels

/// Absolute (power) channel index of the channel, -1 if it is not a power channel.
int getPowerChannelIndex(ChannelAddress channelAddress);
bool isPowerChannel(ChannelAddress channelAddress);
ChannelAddress getChannelAddress(int powerChannelIndex);
bool getChannelAddress(int powerChannelIndex, int &slotIndex, int &channelIndex);
/// The channel of an error of the power channel (scpi::toErrorChannel), 0 if
/// there is no such power channel.
int16_t getErrorChannel(int powerChannelIndex);
/// The first power channel of the module, -1 if it has none.
int getFirstPowerChannelIndex(int slotIndex);

/// The module is enabled, the communication works and the status is received.
bool isOk(int powerChannelIndex);

// status of the channel, from the module (STATus:INSTrument:ISUMmary?)
bool isOutputEnabled(int powerChannelIndex);
bool isTripped(int powerChannelIndex);

/// OUTPut of the channel (applied on the next sync), returns 0 or the
/// SCPI error (always 0 from the control thread, the command is sent later).
/// byUser: the user switches it (ScpiClient::userCommand: the follower of a
/// pair refuses it, a tracked channel switches the tracked channels, one of the
/// split rails both), else
/// BB3+ itself (e.g. the outputs off of a protection). errorPowerChannelIndex is
/// set to the channel that refused it, if it is another one than
/// powerChannelIndex.
int outputEnable(int powerChannelIndex, bool enable, bool byUser = false, int *errorPowerChannelIndex = nullptr);

/// Trigger modes of the voltage and the current, from the module
/// ({VOLTage|CURRent}:MODE?), BB3_TRIGGER_MODE_FIXED if it can't be read. Not from
/// the control thread.
void getTriggerModes(int powerChannelIndex, bb3_trigger_mode_t &uMode, bb3_trigger_mode_t &iMode);
/// Sets both trigger modes, returns 0 or the SCPI error. Not from the control
/// thread.
int setTriggerModes(int powerChannelIndex, bb3_trigger_mode_t mode);

/// The ramp and the output delay of a power channel (the ramp and delay page):
/// the step trigger values ({VOLTage|CURRent}:TRIGgered), the ramp durations
/// ({VOLTage|CURRent}:RAMP:DURation) and the output delay
/// (OUTPut:DELay:DURation) of the module.
struct RampAndDelay {
    /// The voltage or the current is in the trigger mode STEP.
    bool enabled;
    float triggerVoltage;
    float triggerCurrent;
    float voltageRampDuration;
    float currentRampDuration;
    float outputDelayDuration;

    // the limits, from the module (MINimum, MAXimum), not set by setRampAndDelay
    float triggerVoltageMin;
    float triggerVoltageMax;
    float triggerCurrentMin;
    float triggerCurrentMax;
    float voltageRampDurationMin;
};

/// Reads the ramp and delay of the power channel from the module (a value
/// that can't be read is 0, voltageRampDurationMin is then
/// RAMP_DURATION_MIN_VALUE). Not from the control thread.
void getRampAndDelay(int powerChannelIndex, RampAndDelay &rampAndDelay);

/// Sets the ramp and delay of all the power channels (CH_NUM entries, by the
/// power channel index). An enabled channel gets its values and both trigger
/// modes STEP with OUTPut:TRIGgered ON, a disabled channel in the trigger mode
/// STEP gets the trigger mode FIXED. The trigger is aborted (once) before a
/// trigger mode is changed. The follower of a series or parallel coupling is
/// skipped (it has the leader's ramp and delay). Stops at the first error and
/// returns it, 0 if there is none. Not from the control thread.
int setRampAndDelay(const RampAndDelay *rampAndDelay);

} // namespace power_channels
} // namespace eez
