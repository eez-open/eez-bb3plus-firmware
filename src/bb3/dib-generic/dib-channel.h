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


#pragma once

#include <math.h>

#include <vector>

#include <bb3p-dib-module.h>

#include <bb3/index.h>
#include <bb3/psu/power_channels.h>

#include "dib-metadata.h"

namespace eez {
namespace dib_generic {

struct GenericModule;

enum DibChannelType {
    DIB_CHANNEL_TYPE_POWER = 0,
    DIB_CHANNEL_TYPE_DIGITAL_INPUT = 1,
    DIB_CHANNEL_TYPE_DIGITAL_OUTPUT = 2,
    DIB_CHANNEL_TYPE_ANALOG_INPUT = 3,
    DIB_CHANNEL_TYPE_ANALOG_OUTPUT = 4,
    DIB_CHANNEL_TYPE_PWM_SOURCE = 5,
    DIB_CHANNEL_TYPE_RELAY = 6,
    DIB_CHANNEL_TYPE_ROUTE = 7,
    DIB_CHANNEL_TYPE_TEMPERATURE = 8,
    DIB_CHANNEL_TYPE_USER = 1000,
};

// max length of the labels of the non-power channels and of the pins of the
// digital channels
static const size_t CHANNEL_LABEL_MAX_LENGTH = 5;
// pins of the digital input and output channels
static const int NUM_DIGITAL_PINS = 8;

/// Function generator resource of a channel, from the module catalog
/// (SYSTem:CHANnel:FUNCtion?), with the state BB3+ last read from the module.
struct FuncgenResource {
    // U, I, U_AND_I (voltage or current by SOURce:FUNCtion) or DIGITAL (a pin)
    FunctionGeneratorResourceType type;
    char label[16];

    // U or I for U_AND_I: the source mode of the channel
    FunctionGeneratorResourceType currentType;
    TriggerMode triggerMode;

    // the waveform parameters (function_generator::Waveform and the values)
    // and their limits in the current mode (MIN and MAX of the queries)
    int waveform;
    float frequency;
    float phaseShift;
    float amplitude;
    float offset;
    float dutyCycle;
    float frequencyMin;
    float frequencyMax;
    float amplitudeMin;
    float amplitudeMax;

    // incremented when the state above changes, see DibChannel::readTicket
    uint32_t version;
};

/// Channel of a DIB module (from the module metadata). BB3+ keeps its labels
/// (the slot profile) and what it reads from the module over SCPI
/// (dib-module-client.h): the status, the values of the power channels and
/// the function generator resources.
struct DibChannel {
    DibChannelType channelType;
    // Slot index starts from 0. The subchannel index is the index of the
    // channel in the module metadata.
    ChannelAddress channelAddress;
    // index of the channel among the module channels of the same type and
    // the number of them (e.g. AIN1 .. AIN4: 0 .. 3, 4)
    uint8_t typeIndex = 0;
    uint8_t typeCount = 1;

    // label of the non-power channel and the labels of the pins of the
    // digital channels, empty: the default label
    char label[CHANNEL_LABEL_MAX_LENGTH + 1] = { 0 };
    char pinLabels[NUM_DIGITAL_PINS][CHANNEL_LABEL_MAX_LENGTH + 1] = {};

    // power channel: the absolute channel index (CHn), -1 for the other
    // channels, its label and color
    int powerChannelIndex = -1;
    char powerLabel[psu::power_channels::CHANNEL_LABEL_MAX_LENGTH + 1] = { 0 };
    uint8_t color = 0;

    // QUEStionable and OPERation condition (BB3P_QUES_..., BB3P_OPER_...),
    // from STATus:INSTrument:ISUMmary?, set by the PSU thread
    uint16_t quesCondition = 0;
    uint16_t operCondition = BB3P_OPER_OE_OFF;
    bool statusReceived = false;

    // power channel values, read every second: the set values, the measured
    // values (MEASure:VOLTage? and :CURRent?), the temperature (NAN if not
    // measured), the calibration enabled (CALibration:STATe?)
    float uSet = 0;
    float iSet = 0;
    float uMon = 0;
    float iMon = 0;
    float temperature = NAN;
    bool calibrated = true;

    // power channel limits, read after connect: VOLTage? MIN, MAX,
    // CURRent? MIN, MAX, POWer:LIMit? MAX, VOLTage:RAMP:DURation? MIN
    float uMin = 0;
    float uMax = 0;
    float iMin = 0;
    float iMax = 0;
    float pMax = 0;
    float uRampDurationMin = psu::RAMP_DURATION_MIN_VALUE;
    bool limitsReceived = false;

    // analog input: the full scale of the range in use
    // (SENSe:{VOLTage|CURRent}:RANGe:UPPer?), read every second, for the
    // data logging
    float rangeUpper = 0;

    // function generator resources, protected by GenericModule::clientMutex
    std::vector<FuncgenResource> funcgenResources;
    bool funcgenCatalogReceived = false;
    // the newest read of the resources state written so far: a read started
    // before a newer one finished is dropped (GenericModule::takeReadTicket)
    uint32_t funcgenReadTicket = 0;

    DibChannel(DibChannelType channelType_, uint8_t slotIndex, uint8_t subchannelIndex)
        : channelType(channelType_)
    {
        channelAddress.slotIndex = slotIndex;
        channelAddress.subchannelIndex = subchannelIndex;
    }

    bool isPowerChannel() {
        return channelType == DIB_CHANNEL_TYPE_POWER;
    }
    bool hasPins() {
        return channelType == DIB_CHANNEL_TYPE_DIGITAL_INPUT || channelType == DIB_CHANNEL_TYPE_DIGITAL_OUTPUT;
    }
    // e.g. "AIN1", "DIN" (the only digital input channel)
    const char *getDefaultLabel();
    // e.g. "DIN1" for the pin 1 (1 .. NUM_DIGITAL_PINS)
    const char *getDefaultPinLabel(int pin);

    bool isTripped() {
        return (quesCondition & (BB3P_QUES_OVP | BB3P_QUES_OCP | BB3P_QUES_OPP)) != 0;
    }
    bool isOutputEnabled() {
        return !(operCondition & BB3P_OPER_OE_OFF);
    }
};

} // namespace dib_generic
} // namespace eez
