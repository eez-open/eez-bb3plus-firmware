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

#include <scpi/scpi.h>

#include <bb3/tasks.h>
#include <bb3/psu/psu.h>
#include <bb3/psu/power_channels.h>

#include "dib-generic.h"
#include "dib-channel.h"
#include "dib-scpi-client.h"

namespace eez {
namespace psu {

int CH_NUM = 0;

int g_errorPowerChannelIndex;

namespace power_channels {

using namespace dib_generic;

static DibChannel *g_powerChannels[CH_MAX];

} // namespace power_channels
} // namespace psu

namespace dib_generic {

int addPowerChannel(DibChannel *powerChannel) {
    if (psu::CH_NUM >= CH_MAX) {
        return -1;
    }
    powerChannel->powerChannelIndex = psu::CH_NUM;
    psu::power_channels::g_powerChannels[psu::CH_NUM] = powerChannel;
    return psu::CH_NUM++;
}

DibChannel *getPowerChannel(int powerChannelIndex) {
    if (powerChannelIndex < 0 || powerChannelIndex >= psu::CH_NUM) {
        return nullptr;
    }
    return psu::power_channels::g_powerChannels[powerChannelIndex];
}

} // namespace dib_generic

namespace psu {
namespace power_channels {

static DibChannel *get(int powerChannelIndex) {
    return getPowerChannel(powerChannelIndex);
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
    GenericModule *module = getGenericModule(powerChannel->channelAddress.slotIndex);
    return module && module->enabled && module->assets && !module->comm.slotInError &&
        module->getTestResult() == TEST_OK && module->client.isConnected() && powerChannel->statusReceived;
}

bool isOutputEnabled(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    return powerChannel && powerChannel->isOutputEnabled();
}

bool isTripped(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    return powerChannel && powerChannel->isTripped();
}

#define CHANNEL_VALUE(name, defaultValue) \
    auto powerChannel = get(powerChannelIndex); \
    return powerChannel ? powerChannel->name : defaultValue

float getUSet(int powerChannelIndex) { CHANNEL_VALUE(uSet, 0); }
float getISet(int powerChannelIndex) { CHANNEL_VALUE(iSet, 0); }
float getUMon(int powerChannelIndex) { CHANNEL_VALUE(uMon, 0); }
float getIMon(int powerChannelIndex) { CHANNEL_VALUE(iMon, 0); }
float getTemperature(int powerChannelIndex) { CHANNEL_VALUE(temperature, NAN); }

float getUMin(int powerChannelIndex) { CHANNEL_VALUE(uMin, 0); }
float getUMax(int powerChannelIndex) { CHANNEL_VALUE(uMax, 0); }
float getIMin(int powerChannelIndex) { CHANNEL_VALUE(iMin, 0); }
float getIMax(int powerChannelIndex) { CHANNEL_VALUE(iMax, 0); }
float getPMax(int powerChannelIndex) { CHANNEL_VALUE(pMax, 0); }

float getURampDurationMin(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    return powerChannel ? MAX(powerChannel->uRampDurationMin, RAMP_DURATION_MIN_VALUE) : RAMP_DURATION_MIN_VALUE;
}

const char *getLabel(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    return powerChannel ? powerChannel->powerLabel : "";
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
    memcpy(powerChannel->powerLabel, label, length);
    powerChannel->powerLabel[length] = 0;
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

int outputEnable(int powerChannelIndex, bool enable) {
    auto powerChannel = get(powerChannelIndex);
    if (!powerChannel) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }

    ChannelAddress channelAddress = powerChannel->channelAddress;
    if (isPsuThread()) {
        GenericModule *module = getGenericModule(channelAddress.slotIndex);
        if (module) {
            module->client.post([channelAddress, enable] {
                ScpiClient(channelAddress).command("OUTP", { enable });
            });
        }
        return 0;
    }
    return ScpiClient(channelAddress).command("OUTP", { enable });
}

static TriggerMode readTriggerMode(const ScpiClient &scpi, const char *header) {
    ScpiResult result;
    int mode;
    if (scpi.query(header, result) || !result.getChoice(0, TRIGGER_MODE_MNEMONICS, sizeof(TRIGGER_MODE_MNEMONICS) / sizeof(TRIGGER_MODE_MNEMONICS[0]), mode)) {
        return TRIGGER_MODE_FIXED;
    }
    return (TriggerMode)mode;
}

void getTriggerModes(int powerChannelIndex, TriggerMode &uMode, TriggerMode &iMode) {
    ScpiClient scpi(getChannelAddress(powerChannelIndex));
    uMode = readTriggerMode(scpi, "VOLT:MODE?");
    iMode = readTriggerMode(scpi, "CURR:MODE?");
}

int setTriggerModes(int powerChannelIndex, TriggerMode mode) {
    ScpiClient scpi(getChannelAddress(powerChannelIndex));
    int err = scpi.command("VOLT:MODE", { TRIGGER_MODE_MNEMONICS[mode] });
    if (!err) {
        err = scpi.command("CURR:MODE", { TRIGGER_MODE_MNEMONICS[mode] });
    }
    return err;
}

} // namespace power_channels
} // namespace psu
} // namespace eez
