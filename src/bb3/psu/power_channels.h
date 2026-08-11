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
namespace psu {

// Power channels are the channels of the DIB modules (e.g. DCP405+) of the
// type POWER. The module runs the channel (settings, protections,
// calibration, ramps, lists, function generator waveforms) and defines its
// SCPI commands and GUI pages. BB3+ only numbers the power channels (CHn,
// in the order of the slots), keeps the lists (they are streamed to the
// module), runs the trigger and the function generator page and logs the
// measured values. The settings are the custom fields of the module (see
// power_channels::Setting), the state is sent by the module
// (BB3P_FIELD_TAG_POWER_STATE).

/// Number of the power channels.
extern int CH_NUM;

enum TriggerOnListStop {
    TRIGGER_ON_LIST_STOP_OUTPUT_OFF,
    TRIGGER_ON_LIST_STOP_SET_TO_FIRST_STEP,
    TRIGGER_ON_LIST_STOP_SET_TO_LAST_STEP,
    TRIGGER_ON_LIST_STOP_STANDBY
};

static const float OUTPUT_DELAY_DURATION_MIN_VALUE = 0.001f;
static const float OUTPUT_DELAY_DURATION_MAX_VALUE = 10.0f;

static const float RAMP_DURATION_MIN_VALUE = 0.002f;
static const float RAMP_DURATION_MAX_VALUE = 10.0f;

/// Features of the power channel, from the module metadata.
enum ChannelFeatures {
    CH_FEATURE_VOLT = (1 << 0),
    CH_FEATURE_CURRENT = (1 << 1),
    CH_FEATURE_POWER = (1 << 2),
    CH_FEATURE_OE = (1 << 3),
    CH_FEATURE_RPROG = (1 << 5),
    CH_FEATURE_RPOL = (1 << 6),
    CH_FEATURE_CURRENT_DUAL_RANGE = (1 << 7),
    CH_FEATURE_HW_OVP = (1 << 8),
    CH_FEATURE_COUPLING = (1 << 9),
    CH_FEATURE_DINPUT = (1 << 10),
    CH_FEATURE_DOUTPUT = (1 << 11)
};

/// Absolute channel index of the last channel error (e.g. "CH1 list is empty").
extern int g_errorPowerChannelIndex;

namespace power_channels {

static const size_t CHANNEL_LABEL_MAX_LENGTH = 10;

/// Settings of the power channel, the module custom fields with the names
/// ch_u_set, ch_i_set, ...
enum Setting {
    SETTING_U_SET,
    SETTING_I_SET,
    SETTING_U_LIMIT,
    SETTING_I_LIMIT,
    SETTING_P_LIMIT,
    SETTING_OUTPUT_ENABLE,
    SETTING_U_TRIGGER_MODE,
    SETTING_I_TRIGGER_MODE,
    SETTING_U_TRIGGER_LEVEL,
    SETTING_I_TRIGGER_LEVEL,
    SETTING_U_RAMP_DURATION,
    SETTING_I_RAMP_DURATION,
    SETTING_OUTPUT_DELAY,
    SETTING_TRIGGER_OUTPUT_STATE,
    SETTING_TRIGGER_ON_LIST_STOP,
    // function generator waveform parameters of the U and I resources (the
    // BB3+ function generator edits them, the module executes the waveforms)
    SETTING_U_FUNC_WAVEFORM,
    SETTING_U_FUNC_FREQUENCY,
    SETTING_U_FUNC_PHASE_SHIFT,
    SETTING_U_FUNC_AMPLITUDE,
    SETTING_U_FUNC_OFFSET,
    SETTING_U_FUNC_DUTY,
    SETTING_I_FUNC_WAVEFORM,
    SETTING_I_FUNC_FREQUENCY,
    SETTING_I_FUNC_PHASE_SHIFT,
    SETTING_I_FUNC_AMPLITUDE,
    SETTING_I_FUNC_OFFSET,
    SETTING_I_FUNC_DUTY,
    NUM_SETTINGS
};

/// Absolute (power) channel index of the channel, -1 if it is not a power channel.
int getPowerChannelIndex(ChannelAddress channelAddress);
bool isPowerChannel(ChannelAddress channelAddress);
ChannelAddress getChannelAddress(int powerChannelIndex);
bool getChannelAddress(int powerChannelIndex, int &slotIndex, int &subchannelIndex);

/// The module is enabled, the communication works and the state is received.
bool isOk(int powerChannelIndex);

// state of the channel, from the module
bool isOutputEnabled(int powerChannelIndex);
bool isCvMode(int powerChannelIndex);
bool isCcMode(int powerChannelIndex);
bool isTripped(int powerChannelIndex);
/// voltage and current (high range) calibration exists
bool isCalibrated(int powerChannelIndex);
float getUSet(int powerChannelIndex);
float getISet(int powerChannelIndex);
float getUMon(int powerChannelIndex);
float getIMon(int powerChannelIndex);
float getUMonLast(int powerChannelIndex);
float getIMonLast(int powerChannelIndex);
/// NAN if not measured
float getTemperature(int powerChannelIndex);

// parameters of the channel, from the module metadata
float getUMin(int powerChannelIndex);
float getUMax(int powerChannelIndex);
float getIMin(int powerChannelIndex);
float getIMax(int powerChannelIndex);
float getPMax(int powerChannelIndex);
uint32_t getFeatures(int powerChannelIndex);
float getURampDurationMin(int powerChannelIndex);
float roundValue(int powerChannelIndex, Unit unit, float value);

// settings, the module custom fields
float get(int powerChannelIndex, Setting setting);
void set(int powerChannelIndex, Setting setting, float value);
TriggerMode getTriggerMode(int powerChannelIndex, int resourceIndex);
void setTriggerMode(int powerChannelIndex, int resourceIndex, TriggerMode triggerMode);

const char *getLabel(int powerChannelIndex);
const char *getDefaultLabel(int powerChannelIndex);
const char *getLabelOrDefault(int powerChannelIndex);
void setLabel(int powerChannelIndex, const char *label, int length = -1);
uint8_t getColor(int powerChannelIndex);
void setColor(int powerChannelIndex, uint8_t color);

/// The output is enabled by the module (applied on the next DIB SYNC).
void outputEnable(int powerChannelIndex, bool enable);

} // namespace power_channels
} // namespace psu
} // namespace eez
