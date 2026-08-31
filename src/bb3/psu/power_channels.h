/*
 * EEZ Modular Firmware
 * Copyright (C) 2015-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include <eez/core/unit.h>

#include <bb3/index.h>

namespace eez {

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

namespace psu {

// Power channels are the channels of the DIB modules (e.g. DCP405+) of the
// type POWER. The module runs the channel (settings, protections,
// calibration, ramps, lists, function generator waveforms) and defines its
// SCPI commands and GUI pages. BB3+ only numbers the power channels (CHn,
// in the order of the slots), keeps the lists (streamed to the module), runs
// the trigger and the function generator page and logs the measured values.
// BB3+ controls the channel with the module SCPI commands
// (dib_generic::ScpiClient with getChannelAddress), the state below is what
// it reads from the module in the background (dib-module-client.h).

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

/// Absolute (power) channel index of the channel, -1 if it is not a power channel.
int getPowerChannelIndex(ChannelAddress channelAddress);
bool isPowerChannel(ChannelAddress channelAddress);
ChannelAddress getChannelAddress(int powerChannelIndex);
bool getChannelAddress(int powerChannelIndex, int &slotIndex, int &subchannelIndex);

/// The module is enabled, the communication works and the status is received.
bool isOk(int powerChannelIndex);

// status of the channel, from the module (STATus:INSTrument:ISUMmary?)
bool isOutputEnabled(int powerChannelIndex);
bool isTripped(int powerChannelIndex);

// values read every second: VOLTage?, CURRent?, MEASure:VOLTage?,
// MEASure:CURRent?, MEASure:TEMPerature? (NAN if not measured)
float getUSet(int powerChannelIndex);
float getISet(int powerChannelIndex);
float getUMon(int powerChannelIndex);
float getIMon(int powerChannelIndex);
float getTemperature(int powerChannelIndex);

// limits of the channel, read after connect: VOLTage? MIN|MAX, CURRent?
// MIN|MAX, POWer:LIMit? MAX, VOLTage:RAMP:DURation? MIN
float getUMin(int powerChannelIndex);
float getUMax(int powerChannelIndex);
float getIMin(int powerChannelIndex);
float getIMax(int powerChannelIndex);
float getPMax(int powerChannelIndex);
float getURampDurationMin(int powerChannelIndex);

const char *getLabel(int powerChannelIndex);
const char *getDefaultLabel(int powerChannelIndex);
const char *getLabelOrDefault(int powerChannelIndex);
void setLabel(int powerChannelIndex, const char *label, int length = -1);
uint8_t getColor(int powerChannelIndex);
void setColor(int powerChannelIndex, uint8_t color);

/// OUTPut of the channel (applied on the next DIB SYNC), returns 0 or the
/// SCPI error (always 0 from the PSU thread, the command is sent later).
int outputEnable(int powerChannelIndex, bool enable);

/// Trigger modes of the voltage and the current, from the module
/// ({VOLTage|CURRent}:MODE?), TRIGGER_MODE_FIXED if it can't be read. Not from
/// the PSU thread.
void getTriggerModes(int powerChannelIndex, TriggerMode &uMode, TriggerMode &iMode);
/// Sets both trigger modes, returns 0 or the SCPI error. Not from the PSU
/// thread.
int setTriggerModes(int powerChannelIndex, TriggerMode mode);

} // namespace power_channels
} // namespace psu
} // namespace eez
