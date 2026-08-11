/*
 * Copyright (C) 2026-present, Envox d.o.o.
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

#include <math.h>
#include <string.h>
#include <stdio.h>

#include <eez/conf-internal.h>
#include <eez/core/util.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/power_channels.h>

#include "dib-generic.h"
#include "dib-channel.h"

namespace eez {
namespace psu {

int CH_NUM = 0;

int g_errorPowerChannelIndex;

namespace power_channels {

using namespace dib_generic;

static ModulePowerChannel *g_powerChannels[CH_MAX];

} // namespace power_channels
} // namespace psu

namespace dib_generic {

int addPowerChannel(ModulePowerChannel *powerChannel) {
    if (psu::CH_NUM >= CH_MAX) {
        return -1;
    }
    psu::power_channels::g_powerChannels[psu::CH_NUM] = powerChannel;
    return psu::CH_NUM++;
}

ModulePowerChannel *getPowerChannel(int powerChannelIndex) {
    if (powerChannelIndex < 0 || powerChannelIndex >= psu::CH_NUM) {
        return nullptr;
    }
    return psu::power_channels::g_powerChannels[powerChannelIndex];
}

} // namespace dib_generic

namespace psu {
namespace power_channels {

static ModulePowerChannel *get(int powerChannelIndex) {
    return getPowerChannel(powerChannelIndex);
}

static GenericModule *getModule(ModulePowerChannel *powerChannel) {
    return (GenericModule *)g_slots[powerChannel->channelAddress.slotIndex];
}

int getPowerChannelIndex(ChannelAddress channelAddress) {
    for (int i = 0; i < CH_NUM; i++) {
        auto powerChannel = g_powerChannels[i];
        if (
            powerChannel->channelAddress.slotIndex == channelAddress.slotIndex &&
            powerChannel->channelAddress.subchannelIndex == channelAddress.subchannelIndex
        ) {
            return i;
        }
    }
    return -1;
}

bool isPowerChannel(ChannelAddress channelAddress) {
    return getPowerChannelIndex(channelAddress) != -1;
}

ChannelAddress getChannelAddress(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    return powerChannel ? powerChannel->channelAddress : ChannelAddress{};
}

bool getChannelAddress(int powerChannelIndex, int &slotIndex, int &subchannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    if (!powerChannel) {
        return false;
    }
    slotIndex = powerChannel->channelAddress.slotIndex;
    subchannelIndex = powerChannel->channelAddress.subchannelIndex;
    return true;
}

bool isOk(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    if (!powerChannel) {
        return false;
    }
    GenericModule *module = getModule(powerChannel);
    return module->enabled && module->assets && !module->comm.slotInError && module->getTestResult() == TEST_OK && powerChannel->stateReceived;
}

static uint32_t getStateFlags(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    return powerChannel && powerChannel->stateReceived ? powerChannel->state.flags : 0;
}

bool isOutputEnabled(int powerChannelIndex) {
    return (getStateFlags(powerChannelIndex) & BB3P_POWER_STATE_OUTPUT_ENABLED) != 0;
}

bool isCvMode(int powerChannelIndex) {
    return (getStateFlags(powerChannelIndex) & BB3P_POWER_STATE_CV) != 0;
}

bool isCcMode(int powerChannelIndex) {
    return (getStateFlags(powerChannelIndex) & BB3P_POWER_STATE_CC) != 0;
}

bool isTripped(int powerChannelIndex) {
    return (getStateFlags(powerChannelIndex) & (BB3P_POWER_STATE_OVP_TRIPPED | BB3P_POWER_STATE_OCP_TRIPPED | BB3P_POWER_STATE_OPP_TRIPPED)) != 0;
}

bool isCalibrated(int powerChannelIndex) {
    uint32_t flags = getStateFlags(powerChannelIndex);
    return (flags & BB3P_POWER_STATE_U_CAL_EXISTS) && (flags & BB3P_POWER_STATE_I_CAL_EXISTS);
}

#define STATE_VALUE(name) \
    auto powerChannel = get(powerChannelIndex); \
    return powerChannel && powerChannel->stateReceived ? powerChannel->state.name : 0

float getUSet(int powerChannelIndex) { STATE_VALUE(u_set); }
float getISet(int powerChannelIndex) { STATE_VALUE(i_set); }
float getUMon(int powerChannelIndex) { STATE_VALUE(u_mon); }
float getIMon(int powerChannelIndex) { STATE_VALUE(i_mon); }
float getUMonLast(int powerChannelIndex) { STATE_VALUE(u_mon_last); }
float getIMonLast(int powerChannelIndex) { STATE_VALUE(i_mon_last); }

float getTemperature(int powerChannelIndex) {
    if (!(getStateFlags(powerChannelIndex) & BB3P_POWER_STATE_TEMPERATURE_VALID)) {
        return NAN;
    }
    return get(powerChannelIndex)->state.temperature;
}

#define METADATA_VALUE(name) \
    auto powerChannel = get(powerChannelIndex); \
    return powerChannel ? powerChannel->metadata->name : 0

float getUMin(int powerChannelIndex) { METADATA_VALUE(U_MIN); }
float getUMax(int powerChannelIndex) { METADATA_VALUE(U_MAX); }
float getIMin(int powerChannelIndex) { METADATA_VALUE(I_MIN); }
float getIMax(int powerChannelIndex) { METADATA_VALUE(I_MAX); }
float getPMax(int powerChannelIndex) { METADATA_VALUE(PTOT); }
uint32_t getFeatures(int powerChannelIndex) { METADATA_VALUE(FEATURES); }

float getURampDurationMin(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    return powerChannel ? MAX(powerChannel->metadata->U_RAMP_DURATION_MIN_VALUE, RAMP_DURATION_MIN_VALUE) : RAMP_DURATION_MIN_VALUE;
}

float roundValue(int powerChannelIndex, Unit unit, float value) {
    auto powerChannel = get(powerChannelIndex);
    if (!powerChannel) {
        return value;
    }

    float precision;
    if (unit == UNIT_VOLT) {
        precision = powerChannel->metadata->U_RESOLUTION;
    } else if (unit == UNIT_AMPER) {
        // the low current range resolution below its max. current
        if (powerChannel->metadata->I_LOW_RANGE_MAX > 0 && fabsf(value) <= powerChannel->metadata->I_LOW_RANGE_MAX && powerChannel->metadata->I_LOW_RESOLUTION > 0) {
            precision = powerChannel->metadata->I_LOW_RESOLUTION;
        } else {
            precision = powerChannel->metadata->I_RESOLUTION;
        }
    } else if (unit == UNIT_WATT) {
        precision = powerChannel->metadata->P_RESOLUTION;
    } else if (unit == UNIT_SECOND) {
        precision = 0.001f;
    } else {
        return value;
    }

    return precision > 0 ? roundPrec(value, precision) : value;
}

float get(int powerChannelIndex, Setting setting) {
    auto powerChannel = get(powerChannelIndex);
    if (!powerChannel) {
        return 0;
    }
    int fieldIndex = powerChannel->getSettingFieldIndex(setting);
    if (fieldIndex == -1) {
        return 0;
    }
    return getModule(powerChannel)->getDibField(fieldIndex).toFloat();
}

void set(int powerChannelIndex, Setting setting, float value) {
    auto powerChannel = get(powerChannelIndex);
    if (!powerChannel) {
        return;
    }
    int fieldIndex = powerChannel->getSettingFieldIndex(setting);
    if (fieldIndex == -1) {
        return;
    }
    getModule(powerChannel)->setDibField(fieldIndex, Value(value, VALUE_TYPE_FLOAT));
}

TriggerMode getTriggerMode(int powerChannelIndex, int resourceIndex) {
    return (TriggerMode)(int)get(powerChannelIndex, resourceIndex == 0 ? SETTING_U_TRIGGER_MODE : SETTING_I_TRIGGER_MODE);
}

void setTriggerMode(int powerChannelIndex, int resourceIndex, TriggerMode triggerMode) {
    set(powerChannelIndex, resourceIndex == 0 ? SETTING_U_TRIGGER_MODE : SETTING_I_TRIGGER_MODE, (float)triggerMode);
}

const char *getLabel(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    return powerChannel ? powerChannel->label : "";
}

const char *getDefaultLabel(int powerChannelIndex) {
    static char labels[CH_MAX][5];
    if (powerChannelIndex < 0 || powerChannelIndex >= CH_MAX) {
        return "";
    }
    snprintf(labels[powerChannelIndex], sizeof(labels[powerChannelIndex]), "Ch%d", powerChannelIndex + 1);
    return labels[powerChannelIndex];
}

const char *getLabelOrDefault(int powerChannelIndex) {
    const char *label = getLabel(powerChannelIndex);
    return *label ? label : getDefaultLabel(powerChannelIndex);
}

void setLabel(int powerChannelIndex, const char *label, int length) {
    auto powerChannel = get(powerChannelIndex);
    if (!powerChannel) {
        return;
    }
    if (length == -1) {
        length = (int)strlen(label);
    }
    if (length > (int)CHANNEL_LABEL_MAX_LENGTH) {
        length = CHANNEL_LABEL_MAX_LENGTH;
    }
    memcpy(powerChannel->label, label, length);
    powerChannel->label[length] = 0;
}

uint8_t getColor(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    return powerChannel ? powerChannel->color : 0;
}

void setColor(int powerChannelIndex, uint8_t color) {
    auto powerChannel = get(powerChannelIndex);
    if (powerChannel) {
        powerChannel->color = color;
    }
}

void outputEnable(int powerChannelIndex, bool enable) {
    set(powerChannelIndex, SETTING_OUTPUT_ENABLE, enable ? 1.0f : 0.0f);
}

} // namespace power_channels
} // namespace psu
} // namespace eez
