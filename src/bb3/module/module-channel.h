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

#include <vector>

#include <bb3-module.h>

#include "module.h"

#include "module-metadata.h"

namespace eez {
namespace modules {

struct Module;

// the type of the module channel, from SYSTem:CHANnel:CATalog? (BB3_CHANNEL_TYPE_...)
enum ModuleChannelType {
    MODULE_CHANNEL_TYPE_POWER = BB3_CHANNEL_TYPE_POWER,
    MODULE_CHANNEL_TYPE_DIGITAL_INPUT = BB3_CHANNEL_TYPE_DIGITAL_INPUT,
    MODULE_CHANNEL_TYPE_DIGITAL_OUTPUT = BB3_CHANNEL_TYPE_DIGITAL_OUTPUT,
    MODULE_CHANNEL_TYPE_ANALOG_INPUT = BB3_CHANNEL_TYPE_ANALOG_INPUT,
    MODULE_CHANNEL_TYPE_ANALOG_OUTPUT = BB3_CHANNEL_TYPE_ANALOG_OUTPUT,
    MODULE_CHANNEL_TYPE_PWM_SOURCE = BB3_CHANNEL_TYPE_PWM_SOURCE,
    MODULE_CHANNEL_TYPE_RELAY = BB3_CHANNEL_TYPE_RELAY,
    MODULE_CHANNEL_TYPE_ROUTE = BB3_CHANNEL_TYPE_ROUTE,
    MODULE_CHANNEL_TYPE_TEMPERATURE = BB3_CHANNEL_TYPE_TEMPERATURE,
    // a type BB3+ doesn't know
    MODULE_CHANNEL_TYPE_USER = 1000,
};

// pins of the digital input and output channels
static const int NUM_DIGITAL_PINS = 8;

/// Channel of a module (from SYSTem:CHANnel:CATalog?, read at boot, see
/// Module::start) and its status, read from the module over SCPI
/// (module-client.h). Its labels and colors are kept by BB3+
/// (labels-and-colors.h), what BB3+ does with a channel of the type POWER is
/// in power_channels.h.
struct ModuleChannel {
    ModuleChannelType channelType;
    // Slot index starts from 0. The subchannel index is the index of the
    // channel in the module metadata.
    ChannelAddress channelAddress;
    // index of the channel among the module channels of the same type and
    // the number of them (e.g. AIN1 .. AIN4: 0 .. 3, 4)
    uint8_t typeIndex = 0;
    uint8_t typeCount = 1;

    // QUEStionable and OPERation condition (BB3_QUES_..., BB3_OPER_...),
    // from STATus:INSTrument:ISUMmary?, set by the high priority thread
    uint16_t quesCondition = 0;
    uint16_t operCondition = BB3_OPER_OE_OFF;
    bool statusReceived = false;

    ModuleChannel(ModuleChannelType channelType_, uint8_t slotIndex, uint8_t subchannelIndex)
        : channelType(channelType_)
    {
        channelAddress.slotIndex = slotIndex;
        channelAddress.subchannelIndex = subchannelIndex;
    }

    // digital input and output channels have NUM_DIGITAL_PINS pins
    bool hasPins() {
        return channelType == MODULE_CHANNEL_TYPE_DIGITAL_INPUT || channelType == MODULE_CHANNEL_TYPE_DIGITAL_OUTPUT;
    }

    bool isTripped() {
        return (quesCondition & (BB3_QUES_OVP | BB3_QUES_OCP | BB3_QUES_OPP)) != 0;
    }
    bool isOutputEnabled() {
        return !(operCondition & BB3_OPER_OE_OFF);
    }
};

} // namespace modules
} // namespace eez
