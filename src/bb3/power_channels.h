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

#include <bb3/index.h>

namespace eez {

namespace dib_generic {
struct DibChannel;
}

/// What the voltage or the current of a channel does at the trigger
/// ({VOLTage|CURRent}:MODE).
enum TriggerMode {
    TRIGGER_MODE_FIXED,
    TRIGGER_MODE_LIST,
    TRIGGER_MODE_STEP,
    TRIGGER_MODE_FUNCTION_GENERATOR,
};

/// The SCPI mnemonics, by TriggerMode.
static const char *const TRIGGER_MODE_MNEMONICS[] = { "FIX", "LIST", "STEP", "FUNC" };

// Power channels are the channels of the DIB modules (e.g. DCP405+) of the
// type POWER (BB3P_CHANNEL_TYPE_POWER, SYSTem:CHANnel:CATalog?). The module
// runs the channel (settings, protections, calibration, ramps, lists, function
// generator waveforms) and defines its SCPI commands and GUI pages. BB3+
// numbers the power channels (CHn, in the order of the slots), keeps their
// labels and colors (the profile) and the lists (streamed to the module while
// the trigger runs), runs the trigger and the function generator page, puts
// their status in its status registers and logs the measured values.
//
// Everything BB3+ does with a power channel is here or in the trigger, the
// lists and the data logging (trigger.cpp, list_program.cpp, list_feeder.cpp,
// dlog_record.cpp). The DIB module interface (dib-generic) knows the module
// channels only by their type and calls the hooks below, it has no power
// channel logic of its own. BB3+ controls the channel with the module SCPI
// commands (dib_generic::ScpiClient with getChannelAddress), the state below
// is what it reads from the module in the background (dib-module-client.h).

/// Number of the power channels.
extern int CH_NUM;

enum TriggerOnListStop {
    TRIGGER_ON_LIST_STOP_OUTPUT_OFF,
    TRIGGER_ON_LIST_STOP_SET_TO_FIRST_STEP,
    TRIGGER_ON_LIST_STOP_SET_TO_LAST_STEP,
    TRIGGER_ON_LIST_STOP_STANDBY
};

static const float RAMP_DURATION_MIN_VALUE = 0.002f;
static const float RAMP_DURATION_MAX_VALUE = 10.0f;

/// Absolute channel index of the last channel error (e.g. "CH1 list is empty").
extern int g_errorPowerChannelIndex;

namespace power_channels {

static const size_t CHANNEL_LABEL_MAX_LENGTH = 10;

////////////////////////////////////////////////////////////////////////////////
// Hooks called by the DIB module interface (dib-generic)

/// A module channel was created at boot (GenericModule::start): a power
/// channel is registered (CHn, in the order of the slots) and true returned,
/// false for the other channels (and for a power channel when there is no
/// room, CH_MAX).
bool onChannelCreated(dib_generic::DibChannel *channel);

/// The status of a module channel from STATus:INSTrument:ISUMmary? (the high
/// priority thread, dib-module-client.h): the BB3+ status registers of the
/// power channel, the protection trips and the faults. Nothing for the other
/// channels.
void onChannelStatus(dib_generic::DibChannel *channel, uint16_t quesCondition, uint16_t quesEvent, uint16_t operCondition, uint16_t operEvent);

/// The lists of the power channels of the module in the trigger
/// (dib-trigger.cpp, the module SCPI commands, so not from the high priority
/// thread): startLists after INITiate (the lists of the channels in the
/// trigger mode LIST are defined in the module and their first steps sent, 0
/// or the SCPI error), runLists after *TRG (the steps are fed while the
/// module runs), stopLists at ABORt, when the module finished and before
/// INITiate.
int startLists(int slotIndex);
void runLists(int slotIndex);
void stopLists(int slotIndex);
/// A power channel in the trigger mode LIST has the exit condition STANDBY
/// (read by startLists): BB3+ powers down at the end of the run (trigger.cpp).
bool isListExitStandby();

/// High priority thread, every tick: the unit powers down when a power channel
/// stays too hot (the module protects only its channel).
void tick();

/// The modules report the errors of a channel as the errors of CH1 (e.g.
/// SCPI_ERROR_CH1_FAULT_DETECTED, they don't know the CHn of their channels):
/// the error of the power channel, the other errors as they are.
int toChannelError(int err, int powerChannelIndex);

////////////////////////////////////////////////////////////////////////////////
// The power channels

/// Absolute (power) channel index of the channel, -1 if it is not a power channel.
int getPowerChannelIndex(ChannelAddress channelAddress);
bool isPowerChannel(ChannelAddress channelAddress);
ChannelAddress getChannelAddress(int powerChannelIndex);
bool getChannelAddress(int powerChannelIndex, int &slotIndex, int &subchannelIndex);
/// The first power channel of the module, -1 if it has none.
int getFirstPowerChannelIndex(int slotIndex);

/// The module is enabled, the communication works and the status is received.
bool isOk(int powerChannelIndex);

// status of the channel, from the module (STATus:INSTrument:ISUMmary?)
bool isOutputEnabled(int powerChannelIndex);
bool isTripped(int powerChannelIndex);

// label and color of the channel, kept by BB3+ (the profile), not cleared by *RST
const char *getLabel(int powerChannelIndex);
const char *getDefaultLabel(int powerChannelIndex);
const char *getLabelOrDefault(int powerChannelIndex);
void setLabel(int powerChannelIndex, const char *label, int length = -1);
uint8_t getColor(int powerChannelIndex);
void setColor(int powerChannelIndex, uint8_t color);

/// OUTPut of the channel (applied on the next DIB SYNC), returns 0 or the
/// SCPI error (always 0 from the high priority thread, the command is sent later).
int outputEnable(int powerChannelIndex, bool enable);

/// Trigger modes of the voltage and the current, from the module
/// ({VOLTage|CURRent}:MODE?), TRIGGER_MODE_FIXED if it can't be read. Not from
/// the high priority thread.
void getTriggerModes(int powerChannelIndex, TriggerMode &uMode, TriggerMode &iMode);
/// Sets both trigger modes, returns 0 or the SCPI error. Not from the high priority
/// thread.
int setTriggerModes(int powerChannelIndex, TriggerMode mode);

} // namespace power_channels
} // namespace eez
