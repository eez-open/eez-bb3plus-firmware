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

#include <atomic>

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

/// Channel of a DIB module (from the module metadata).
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

    DibChannel(DibChannelType channelType_, uint8_t slotIndex, uint8_t subchannelIndex)
        : channelType(channelType_)
    {
        channelAddress.slotIndex = slotIndex;
        channelAddress.subchannelIndex = subchannelIndex;
    }

    bool hasPins() {
        return channelType == DIB_CHANNEL_TYPE_DIGITAL_INPUT || channelType == DIB_CHANNEL_TYPE_DIGITAL_OUTPUT;
    }
    // e.g. "AIN1", "DIN" (the only digital input channel)
    const char *getDefaultLabel();
    // e.g. "DIN1" for the pin 1 (1 .. NUM_DIGITAL_PINS)
    const char *getDefaultPinLabel(int pin);

    // function generator resources of the channel run by the module, see
    // FieldFuncgenResource
    virtual int getNumFuncgenResources() { return 0; }
    virtual struct FieldFuncgenResource *getFuncgenResource(int resourceIndex) { return nullptr; }

    virtual void queueFields() {}
    // value points to the field value, after the channel index
    virtual void onFieldReceived(uint16_t tag, const uint8_t *value, uint32_t valueLength) {}
    // PSU thread
    virtual void tick() {}

protected:
    GenericModule *getModule();
};

////////////////////////////////////////////////////////////////////////////////

/// Function generator resource of a non-power channel run by the module: the
/// trigger mode and the waveform parameters are the module fields
/// <prefix>_trigger_mode (TriggerMode), <prefix>_func_waveform
/// (function_generator::Waveform), <prefix>_func_frequency, _phase_shift,
/// _amplitude, _offset and _duty (e.g. dout1_, aout1_), the limits are the
/// optional output fields <prefix>_func_freq_max, <prefix>_func_amp_min and
/// <prefix>_func_amp_max (or <group>_func_..., e.g. dout_func_freq_max).
/// BB3+ function generator and the fields are kept in sync (see sync()).
struct FieldFuncgenResource {
    static const int NUM_PARAMETERS = 6;

    // fields: trigger mode, waveform, frequency .. duty, -1 if missing
    int fieldIndex[1 + NUM_PARAMETERS];
    int freqMaxFieldIndex;
    int ampMinFieldIndex;
    int ampMaxFieldIndex;

    void init(GenericModule *module, const char *prefix, const char *group);
    bool exists() { return fieldIndex[0] != -1; }

    TriggerMode getTriggerMode(GenericModule *module);
    void setTriggerMode(GenericModule *module, TriggerMode triggerMode);
    void getFrequencyInfo(GenericModule *module, float &min, float &max);
    void getAmplitudeInfo(GenericModule *module, FunctionGeneratorResourceType resourceType, float &min, float &max);

    // PSU thread: the trigger mode changes and the waveform parameters are
    // synchronized with the function generator
    void sync(GenericModule *module, ChannelAddress channelAddress, int resourceIndex);

private:
    bool present = false;
    int triggerModeSeen = -1;
    float parametersSent[NUM_PARAMETERS];
};

////////////////////////////////////////////////////////////////////////////////

/// Power channel, run by the module. It sends its state in
/// BB3P_FIELD_TAG_POWER_STATE, its settings are the custom fields ch_u_set,
/// ... (see psu::power_channels).
struct ModulePowerChannel : public DibChannel {
    const PowerChannelMetadata *metadata;
    int powerChannelIndex;

    BB3P_PowerState state;
    std::atomic<bool> stateReceived{false};

    char label[psu::power_channels::CHANNEL_LABEL_MAX_LENGTH + 1] = { 0 };
    uint8_t color = 0;

    ModulePowerChannel(uint8_t slotIndex, uint8_t subchannelIndex, int powerChannelIndex, const PowerChannelMetadata *metadata);

    void queueFields() override;
    void onFieldReceived(uint16_t tag, const uint8_t *value, uint32_t valueLength) override;
    void tick() override;

    // index of the custom field of the setting, -1 if the module doesn't
    // have it (or its assets are not received yet)
    int getSettingFieldIndex(psu::power_channels::Setting setting);

    // after the module restart (resync)
    void resetSentState();

private:
    int settingFieldIndex[psu::power_channels::NUM_SETTINGS];
    bool settingFieldIndexFound = false;

    uint32_t channelIndexSentMs = 0;

    // BB3P_FIELD_TAG_POWER_EVENT received (comm thread), handled in tick()
    // (PSU thread)
    static const int EVENTS_SIZE = 8;
    uint16_t events[EVENTS_SIZE];
    std::atomic<uint32_t> eventsWrite{0};
    uint32_t eventsRead = 0;

    // QUES and OPER bits of the module applied to the BB3+ registers
    uint16_t quesBits = 0;
    uint16_t operBits = 0;

    // BB3P_FIELD_TAG_POWER_LIST_REQUEST, answered in queueFields()
    std::atomic<bool> listRequestPending{false};
    std::atomic<uint32_t> listRequestFirstStep{0};
    std::atomic<uint8_t> listRequestNumPoints{0};
    void sendListPoints();

    // function generator: the waveform parameters of the U and I resources
    // are the module fields ch_u_func_*, ch_i_func_*
    bool funcResourcePresent[2] = { false, false };
    // trigger modes of the U and I resources last seen, -1 none: the
    // resources in the trigger mode FUNC are in the function generator
    int triggerModeSeen[2] = { -1, -1 };
    float funcParametersSent[2][6];
    void syncFunctionGeneratorParameters();

    void powerFault();
};

////////////////////////////////////////////////////////////////////////////////

struct DigitalInputChannel : public DibChannel {
    DigitalInputChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_DIGITAL_INPUT, slotIndex, subchannelIndex) {}
};

/// Function generator resources (pins): fields dout1_* .. dout8_*
struct DigitalOutputChannel : public DibChannel {
    DigitalOutputChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_DIGITAL_OUTPUT, slotIndex, subchannelIndex) {}

    int getNumFuncgenResources() override;
    FieldFuncgenResource *getFuncgenResource(int resourceIndex) override;
    void tick() override;

private:
    bool resourcesFound = false;
    int numResources = 0;
    FieldFuncgenResource resources[NUM_DIGITAL_PINS];
    void findResources();
};

struct AnalogInputChannel : public DibChannel {
    AnalogInputChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_ANALOG_INPUT, slotIndex, subchannelIndex) {}
};

/// Function generator resource: fields aout<n>_* (n: AnalogOutput channel
/// number), U or I by the source mode field aout<n>_mode (0 current, 1
/// voltage) if the module has it, otherwise U
struct AnalogOutputChannel : public DibChannel {
    AnalogOutputChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_ANALOG_OUTPUT, slotIndex, subchannelIndex) {}

    int getNumFuncgenResources() override;
    FieldFuncgenResource *getFuncgenResource(int resourceIndex) override;
    void tick() override;

    // field index of aout<n>_mode, -1 if none
    int getModeFieldIndex();

private:
    bool resourceFound = false;
    int modeFieldIndex = -1;
    FieldFuncgenResource resource;
    void findResource();
};

struct PWMSourceChannel : public DibChannel {
    PWMSourceChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_PWM_SOURCE, slotIndex, subchannelIndex) {}
};

struct RelayChannel : public DibChannel {
    RelayChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_RELAY, slotIndex, subchannelIndex) {}
};

struct RouteChannel : public DibChannel {
    RouteChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_ROUTE, slotIndex, subchannelIndex) {}
};

struct TemperatureChannel : public DibChannel {
    TemperatureChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_TEMPERATURE, slotIndex, subchannelIndex) {}
};

struct UserChannel : public DibChannel {
    UserChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_USER, slotIndex, subchannelIndex) {}
};

struct UnknownChannel : public DibChannel {
    UnknownChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_USER, slotIndex, subchannelIndex) {}
};

} // namespace dib_generic
} // namespace eez
