/*
 * EEZ Modular Firmware
 * Copyright (C) 2020-present, Envox d.o.o.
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

#include <eez/conf-internal.h>

#include <stdio.h>

#include <eez/core/util.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/channel.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/ramp.h>
#include <bb3/psu/trigger.h>

namespace eez {
namespace psu {
namespace ramp {

static struct {
    int state;
    float startTime;
    float currentTime;
    bool voltageRampDone;
    bool currentRampDone;
} g_execution[CH_MAX];

int g_numChannelsWithVisibleCounters;
int g_channelsWithVisibleCounters[CH_MAX];

static bool g_active;

static void setActive(bool active, bool forceUpdate = false);

void executionStart(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int powerChannelIndex = channel_dispatcher::getPowerChannelIndex(slotAndSubchannelIndex);
    g_execution[powerChannelIndex].state = 1;

    // Some modules (e.g. DCP405+) execute the ramp on their own onboard MCU:
    // the parameters are handed off once here and the module drives the DAC
    // itself. BB3+ still tracks the delay/duration below (see tick()) purely
    // to know when the ramp is done and the trigger can be finished.
    bool hwRamp = PowerChannel::get(powerChannelIndex).hasHardwareOutputRamp();

    float outputDelayDuration = channel_dispatcher::getOutputDelayDuration(slotAndSubchannelIndex);

    float uRampDuration = channel_dispatcher::getVoltageRampDuration(slotAndSubchannelIndex);
    float uTriggerLevel = channel_dispatcher::getUValue(slotAndSubchannelIndex)->triggerLevel;
    if (outputDelayDuration < OUTPUT_DELAY_DURATION_MIN_VALUE && uRampDuration < channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->U_RAMP_DURATION_MIN_VALUE) {
        channel_dispatcher::setVoltage(slotAndSubchannelIndex, uTriggerLevel);
        g_execution[powerChannelIndex].voltageRampDone = true;
    } else if (hwRamp) {
        PowerChannel::get(powerChannelIndex).setVoltageRamp(outputDelayDuration, uRampDuration, uTriggerLevel);
        g_execution[powerChannelIndex].voltageRampDone = false;
    } else {
        channel_dispatcher::setVoltage(slotAndSubchannelIndex, 0);
        g_execution[powerChannelIndex].voltageRampDone = false;
    }

    float iRampDuration = channel_dispatcher::getCurrentRampDuration(slotAndSubchannelIndex);
    float iTriggerLevel = channel_dispatcher::getIValue(slotAndSubchannelIndex)->triggerLevel;
    if (outputDelayDuration < OUTPUT_DELAY_DURATION_MIN_VALUE && iRampDuration < RAMP_DURATION_MIN_VALUE) {
        channel_dispatcher::setCurrent(slotAndSubchannelIndex, iTriggerLevel);
        g_execution[powerChannelIndex].currentRampDone = true;
    } else if (hwRamp) {
        PowerChannel::get(powerChannelIndex).setCurrentRamp(outputDelayDuration, iRampDuration, iTriggerLevel);
        g_execution[powerChannelIndex].currentRampDone = false;
    } else {
        channel_dispatcher::setCurrent(slotAndSubchannelIndex, 0);
        g_execution[powerChannelIndex].currentRampDone = false;
    }

    setActive(true, true);
}

void tick() {
    bool active = false;

    float tick = micros() / 1000000.0f;

    for (int i = 0; i < CH_NUM; i++) {
        if (g_execution[i].state) {
            int slotIndex, subchannelIndex;
            channel_dispatcher::getSlotAndSubchannelIndexFromPowerChannelIndex(i, slotIndex, subchannelIndex);
            SlotAndSubchannelIndex slotAndSubchannelIndex{slotIndex, subchannelIndex};
            if (channel_dispatcher::isOutputEnabled(slotAndSubchannelIndex)) {
                g_execution[i].currentTime = tick;

                if (g_execution[i].state == 1) {
                    g_execution[i].startTime = tick;
                    g_execution[i].state = 2;
                }

                float outputDelayDuration = channel_dispatcher::getOutputDelayDuration(slotAndSubchannelIndex);

                if (g_execution[i].state == 2) {
                    if (tick >= g_execution[i].startTime + outputDelayDuration) {
                        g_execution[i].state = 3;
                    }
                }

                if (g_execution[i].state == 3) {
                    bool hwRamp = PowerChannel::get(i).hasHardwareOutputRamp();

                    float uRampDuration = channel_dispatcher::getVoltageRampDuration(slotAndSubchannelIndex);
                    float uTriggerLevel = channel_dispatcher::getUValue(slotAndSubchannelIndex)->triggerLevel;
                    if (tick < g_execution[i].startTime + outputDelayDuration + uRampDuration) {
                        if (!hwRamp) {
                            channel_dispatcher::setVoltage(slotAndSubchannelIndex, uTriggerLevel * (tick - g_execution[i].startTime - outputDelayDuration) / uRampDuration);
                        }
                    } else if (!g_execution[i].voltageRampDone) {
                        channel_dispatcher::setVoltage(slotAndSubchannelIndex, uTriggerLevel);
                        g_execution[i].voltageRampDone = true;
                    }

                    float iRampDuration = channel_dispatcher::getCurrentRampDuration(slotAndSubchannelIndex);
                    float iTriggerLevel = channel_dispatcher::getIValue(slotAndSubchannelIndex)->triggerLevel;
                    if (tick < g_execution[i].startTime + outputDelayDuration + iRampDuration) {
                        if (!hwRamp) {
                            channel_dispatcher::setCurrent(slotAndSubchannelIndex, iTriggerLevel * (tick - g_execution[i].startTime - outputDelayDuration) / iRampDuration);
                        }
                    } else if (!g_execution[i].currentRampDone) {
                        channel_dispatcher::setCurrent(slotAndSubchannelIndex, iTriggerLevel);
                        g_execution[i].currentRampDone = true;
                    }

                    if (g_execution[i].voltageRampDone && g_execution[i].currentRampDone) {
                        trigger::setTriggerFinished(slotAndSubchannelIndex);
                        g_execution[i].state = 0;
                    }
                }
            }

            if (g_execution[i].state) {
                active = true;
            }
        }
    }

    if (active != g_active) {
        setActive(active);
    }
}

bool isActive() {
    return g_active;
}

bool isActive(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    return g_execution[channel_dispatcher::getPowerChannelIndex(slotAndSubchannelIndex)].state != 0;
}

void abort() {
    for (int i = 0; i < CH_NUM; ++i) {
        if (g_execution[i].state != 0) {
            g_execution[i].state = 0;
        }
    }

    setActive(false, true);
}

void getCountdownTime(int powerChannelIndex, uint32_t &remaining, uint32_t &total) {
    if (g_execution[powerChannelIndex].state) {
        int slotIndex, subchannelIndex;
        channel_dispatcher::getSlotAndSubchannelIndexFromPowerChannelIndex(powerChannelIndex, slotIndex, subchannelIndex);
        SlotAndSubchannelIndex slotAndSubchannelIndex{slotIndex, subchannelIndex};
        float duration = channel_dispatcher::getOutputDelayDuration(slotAndSubchannelIndex) + MAX(channel_dispatcher::getVoltageRampDuration(slotAndSubchannelIndex), channel_dispatcher::getCurrentRampDuration(slotAndSubchannelIndex));
        total = (uint32_t)roundf(duration);
        if (g_execution[powerChannelIndex].state == 1) {
            remaining = total;
        } else {
            int32_t aux = (int32_t)roundf(g_execution[powerChannelIndex].startTime + duration - g_execution[powerChannelIndex].currentTime);
            if (aux > 0) {
                remaining = aux;
            } else {
                remaining = 0;
            }
        }
    } else {
        remaining = 0;
        total = 0;
    }
}

static void updateChannelsWithVisibleCountersList() {
    g_numChannelsWithVisibleCounters = 0;
    for (int powerChannelIndex = 0; powerChannelIndex < CH_NUM; powerChannelIndex++) {
        uint32_t remaining;
        uint32_t total;
        getCountdownTime(powerChannelIndex, remaining, total);
        if (total >= CONF_RAMP_COUNDOWN_DISPLAY_THRESHOLD) {
            g_channelsWithVisibleCounters[g_numChannelsWithVisibleCounters++] = powerChannelIndex;
        }
    }
}

static void setActive(bool active, bool forceUpdate) {
    if (g_active != active) {
        g_active = active;
        updateChannelsWithVisibleCountersList();
    } else {
        if (forceUpdate) {
            updateChannelsWithVisibleCountersList();
        }
    }
}

}
}
} // namespace eez::psu::ramp
