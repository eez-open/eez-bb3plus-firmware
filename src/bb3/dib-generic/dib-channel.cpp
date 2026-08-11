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

#include <eez/conf-internal.h>

#include <bb3p-dib-module.h>

#include <bb3/psu/psu.h>
#include <bb3/debug_log.h>
#include <bb3/psu/event_queue.h>
#include <bb3/psu/list_program.h>
#include <bb3/scpi/regs.h>
#include <bb3/function_generator.h>

#include "dib-generic.h"
#include "dib-channel.h"

namespace eez {

using namespace psu;

namespace dib_generic {

////////////////////////////////////////////////////////////////////////////////

GenericModule *DibChannel::getModule() {
    return (GenericModule *)g_slots[channelAddress.slotIndex];
}

static const char *getTypeLabel(DibChannelType channelType) {
    switch (channelType) {
    case DIB_CHANNEL_TYPE_DIGITAL_INPUT: return "DIN";
    case DIB_CHANNEL_TYPE_DIGITAL_OUTPUT: return "DOUT";
    case DIB_CHANNEL_TYPE_ANALOG_INPUT: return "AIN";
    case DIB_CHANNEL_TYPE_ANALOG_OUTPUT: return "AOUT";
    case DIB_CHANNEL_TYPE_PWM_SOURCE: return "PWM";
    case DIB_CHANNEL_TYPE_RELAY: return "REL";
    case DIB_CHANNEL_TYPE_ROUTE: return "RT";
    case DIB_CHANNEL_TYPE_TEMPERATURE: return "TEMP";
    default: return "CH";
    }
}

const char *DibChannel::getDefaultLabel() {
    static char defaultLabel[CHANNEL_LABEL_MAX_LENGTH + 1];
    if (typeCount > 1) {
        snprintf(defaultLabel, sizeof(defaultLabel), "%s%d", getTypeLabel(channelType), typeIndex + 1);
    } else {
        snprintf(defaultLabel, sizeof(defaultLabel), "%s", getTypeLabel(channelType));
    }
    return defaultLabel;
}

const char *DibChannel::getDefaultPinLabel(int pin) {
    static char defaultLabel[CHANNEL_LABEL_MAX_LENGTH + 1];
    char channelLabel[CHANNEL_LABEL_MAX_LENGTH + 1];
    snprintf(channelLabel, sizeof(channelLabel), "%s", getDefaultLabel());
    snprintf(defaultLabel, sizeof(defaultLabel), "%s%d", channelLabel, pin);
    return defaultLabel;
}

////////////////////////////////////////////////////////////////////////////////
// Function generator resources of the non-power channels (fields)

static const char *g_funcgenFieldNames[1 + FieldFuncgenResource::NUM_PARAMETERS] = {
    "trigger_mode",
    "func_waveform",
    "func_frequency",
    "func_phase_shift",
    "func_amplitude",
    "func_offset",
    "func_duty"
};

static int findField(GenericModule *module, const char *prefix, const char *name) {
    char fieldName[64];
    snprintf(fieldName, sizeof(fieldName), "%s_%s", prefix, name);
    return module->findDibField(fieldName);
}

void FieldFuncgenResource::init(GenericModule *module, const char *prefix, const char *group) {
    for (int i = 0; i < 1 + NUM_PARAMETERS; i++) {
        fieldIndex[i] = findField(module, prefix, g_funcgenFieldNames[i]);
    }
    freqMaxFieldIndex = findField(module, prefix, "func_freq_max");
    if (freqMaxFieldIndex == -1) {
        freqMaxFieldIndex = findField(module, group, "func_freq_max");
    }
    ampMinFieldIndex = findField(module, prefix, "func_amp_min");
    if (ampMinFieldIndex == -1) {
        ampMinFieldIndex = findField(module, group, "func_amp_min");
    }
    ampMaxFieldIndex = findField(module, prefix, "func_amp_max");
    if (ampMaxFieldIndex == -1) {
        ampMaxFieldIndex = findField(module, group, "func_amp_max");
    }
}

TriggerMode FieldFuncgenResource::getTriggerMode(GenericModule *module) {
    if (fieldIndex[0] == -1) {
        return TRIGGER_MODE_FIXED;
    }
    return (TriggerMode)module->getDibField(fieldIndex[0]).toInt32();
}

void FieldFuncgenResource::setTriggerMode(GenericModule *module, TriggerMode triggerMode) {
    if (fieldIndex[0] != -1) {
        module->setDibField(fieldIndex[0], Value((int)triggerMode, VALUE_TYPE_INT32));
    }
}

void FieldFuncgenResource::getFrequencyInfo(GenericModule *module, float &min, float &max) {
    min = 0.01f;
    max = freqMaxFieldIndex != -1 ? module->getDibField(freqMaxFieldIndex).toFloat() : 1000.0f;
    if (!(max > min)) {
        max = 1000.0f;
    }
}

void FieldFuncgenResource::getAmplitudeInfo(GenericModule *module, FunctionGeneratorResourceType resourceType, float &min, float &max) {
    if (ampMinFieldIndex != -1 && ampMaxFieldIndex != -1) {
        min = module->getDibField(ampMinFieldIndex).toFloat();
        max = module->getDibField(ampMaxFieldIndex).toFloat();
        if (max > min) {
            return;
        }
    }
    // digital: low (0) and high (1)
    min = 0;
    max = 1.0f;
}

static float getWaveformParameterValue(function_generator::WaveformParameters *waveformParameters, int parameterIndex);
static void setWaveformParameterValue(function_generator::WaveformParameters *waveformParameters, int parameterIndex, float value);

// The same as ModulePowerChannel::syncFunctionGeneratorParameters for one
// resource.
void FieldFuncgenResource::sync(GenericModule *module, ChannelAddress channelAddress, int resourceIndex) {
    if (!exists()) {
        return;
    }

    int triggerMode = (int)getTriggerMode(module);
    if (triggerMode != triggerModeSeen) {
        triggerModeSeen = triggerMode;
        function_generator::onTriggerModeChanged(channelAddress, resourceIndex, (TriggerMode)triggerMode, nullptr);
    }

    auto waveformParameters = function_generator::getWaveformParameters(channelAddress, resourceIndex);
    if (!waveformParameters) {
        present = false;
        return;
    }

    for (int parameterIndex = 0; parameterIndex < NUM_PARAMETERS; parameterIndex++) {
        int index = fieldIndex[1 + parameterIndex];
        if (index == -1) {
            continue;
        }

        float moduleValue = module->getDibField(index).toFloat();

        if (!present) {
            setWaveformParameterValue(waveformParameters, parameterIndex, moduleValue);
            parametersSent[parameterIndex] = moduleValue;
            continue;
        }

        float localValue = getWaveformParameterValue(waveformParameters, parameterIndex);
        if (localValue != parametersSent[parameterIndex]) {
            parametersSent[parameterIndex] = localValue;
            module->setDibField(index, Value(localValue, VALUE_TYPE_FLOAT));
        } else if (moduleValue != parametersSent[parameterIndex]) {
            parametersSent[parameterIndex] = moduleValue;
            setWaveformParameterValue(waveformParameters, parameterIndex, moduleValue);
        }
    }

    present = true;
}

void DigitalOutputChannel::findResources() {
    GenericModule *module = getModule();
    if (resourcesFound || !module->assets) {
        return;
    }
    resourcesFound = true;
    // the pins of the first digital output channel: dout1 .. dout8, of the
    // others: dout<channel>_<pin>
    char group[16];
    if (typeIndex == 0) {
        snprintf(group, sizeof(group), "dout");
    } else {
        snprintf(group, sizeof(group), "dout%d", typeIndex + 1);
    }
    for (int pin = 0; pin < NUM_DIGITAL_PINS; pin++) {
        char prefix[24];
        if (typeIndex == 0) {
            snprintf(prefix, sizeof(prefix), "dout%d", pin + 1);
        } else {
            snprintf(prefix, sizeof(prefix), "dout%d_%d", typeIndex + 1, pin + 1);
        }
        resources[pin].init(module, prefix, group);
        if (!resources[pin].exists()) {
            break;
        }
        numResources = pin + 1;
    }
}

int DigitalOutputChannel::getNumFuncgenResources() {
    findResources();
    return numResources;
}

FieldFuncgenResource *DigitalOutputChannel::getFuncgenResource(int resourceIndex) {
    findResources();
    return resourceIndex >= 0 && resourceIndex < numResources ? &resources[resourceIndex] : nullptr;
}

void DigitalOutputChannel::tick() {
    findResources();
    GenericModule *module = getModule();
    if (!module->enabled) {
        return;
    }
    for (int i = 0; i < numResources; i++) {
        resources[i].sync(module, channelAddress, i);
    }
}

void AnalogOutputChannel::findResource() {
    GenericModule *module = getModule();
    if (resourceFound || !module->assets) {
        return;
    }
    resourceFound = true;
    char prefix[16];
    snprintf(prefix, sizeof(prefix), "aout%d", typeIndex + 1);
    resource.init(module, prefix, "aout");
    modeFieldIndex = findField(module, prefix, "mode");
}

int AnalogOutputChannel::getNumFuncgenResources() {
    findResource();
    return resource.exists() ? 1 : 0;
}

FieldFuncgenResource *AnalogOutputChannel::getFuncgenResource(int resourceIndex) {
    findResource();
    return resourceIndex == 0 && resource.exists() ? &resource : nullptr;
}

int AnalogOutputChannel::getModeFieldIndex() {
    findResource();
    return modeFieldIndex;
}

void AnalogOutputChannel::tick() {
    findResource();
    GenericModule *module = getModule();
    if (!module->enabled) {
        return;
    }
    resource.sync(module, channelAddress, 0);
}

////////////////////////////////////////////////////////////////////////////////

static const char *g_settingFieldNames[power_channels::NUM_SETTINGS] = {
    "ch_u_set",
    "ch_i_set",
    "ch_u_limit",
    "ch_i_limit",
    "ch_p_limit",
    "ch_output_enable",
    "ch_u_trigger_mode",
    "ch_i_trigger_mode",
    "ch_u_trigger_level",
    "ch_i_trigger_level",
    "ch_u_ramp_duration",
    "ch_i_ramp_duration",
    "ch_output_delay",
    "ch_trigger_output_state",
    "ch_trigger_on_list_stop",
    "ch_u_func_waveform",
    "ch_u_func_frequency",
    "ch_u_func_phase_shift",
    "ch_u_func_amplitude",
    "ch_u_func_offset",
    "ch_u_func_duty",
    "ch_i_func_waveform",
    "ch_i_func_frequency",
    "ch_i_func_phase_shift",
    "ch_i_func_amplitude",
    "ch_i_func_offset",
    "ch_i_func_duty"
};

ModulePowerChannel::ModulePowerChannel(uint8_t slotIndex, uint8_t subchannelIndex, int powerChannelIndex_, const PowerChannelMetadata *metadata_)
    : DibChannel(DIB_CHANNEL_TYPE_POWER, slotIndex, subchannelIndex), metadata(metadata_), powerChannelIndex(powerChannelIndex_)
{
    memset(&state, 0, sizeof(state));
}


int ModulePowerChannel::getSettingFieldIndex(power_channels::Setting setting) {
    if (!settingFieldIndexFound) {
        GenericModule *module = getModule();
        if (!module->assets) {
            return -1;
        }
        for (int i = 0; i < power_channels::NUM_SETTINGS; i++) {
            settingFieldIndex[i] = module->findDibField(g_settingFieldNames[i]);
            if (settingFieldIndex[i] == -1) {
                printf("CH%d module field %s not found\n", powerChannelIndex + 1, g_settingFieldNames[i]);
            }
        }
        settingFieldIndexFound = true;
    }
    return settingFieldIndex[setting];
}

void ModulePowerChannel::resetSentState() {
    channelIndexSentMs = 0;
}

void ModulePowerChannel::queueFields() {
    // the module uses the absolute channel index in the errors (CHn fault
    // detected, ...), it is sent periodically so the module gets it also
    // after its restart
    uint32_t now = millis();
    if (channelIndexSentMs == 0 || now - channelIndexSentMs >= 1000) {
        channelIndexSentMs = now == 0 ? 1 : now;
        uint8_t index = (uint8_t)powerChannelIndex;
        getModule()->sendChannelField(channelAddress.subchannelIndex, BB3P_FIELD_TAG_POWER_CHANNEL_INDEX, &index, sizeof(index));
    }

    if (listRequestPending.exchange(false)) {
        sendListPoints();
    }
}

// comm thread
void ModulePowerChannel::onFieldReceived(uint16_t tag, const uint8_t *value, uint32_t valueLength) {
    if (tag == BB3P_FIELD_TAG_POWER_STATE) {
        if (valueLength == sizeof(state)) {
            memcpy(&state, value, sizeof(state));
            stateReceived = true;
        }
    } else if (tag == BB3P_FIELD_TAG_POWER_EVENT) {
        uint16_t event;
        if (valueLength == sizeof(event)) {
            memcpy(&event, value, sizeof(event));
            uint32_t write = eventsWrite;
            if (write - eventsRead < EVENTS_SIZE) {
                events[write % EVENTS_SIZE] = event;
                eventsWrite = write + 1;
            }
        }
    } else if (tag == BB3P_FIELD_TAG_POWER_LIST_REQUEST) {
        if (valueLength == sizeof(uint32_t) + sizeof(uint8_t)) {
            uint32_t firstStep;
            memcpy(&firstStep, value, sizeof(firstStep));
            listRequestFirstStep = firstStep;
            listRequestNumPoints = value[sizeof(uint32_t)];
            listRequestPending = true;
        }
    }
}

void ModulePowerChannel::powerFault() {
    DebugLogError(debug_log::LEVEL_BASIC, "dib", "Ch%d power not OK", powerChannelIndex + 1);
    generateChannelError(SCPI_ERROR_CH1_FAULT_DETECTED, powerChannelIndex);
    powerDownOnlyPowerChannels();
}

// PSU thread
void ModulePowerChannel::tick() {
    if (!stateReceived || !getModule()->enabled) {
        return;
    }

    if (!(state.flags & BB3P_POWER_STATE_POWER_OK)) {
        if (g_powerIsUp) {
            powerFault();
        }
        return;
    }

    syncFunctionGeneratorParameters();

    // status registers (D10): the QUES and OPER INSTrument summary bits of
    // the module
    uint16_t changed = quesBits ^ state.ques_bits;
    for (int bit = 0; bit < 16; bit++) {
        if (changed & (1 << bit)) {
            scpi::reg_set_ques_isum_bit(powerChannelIndex, 1 << bit, (state.ques_bits & (1 << bit)) != 0);
        }
    }
    quesBits = state.ques_bits;

    changed = operBits ^ state.oper_bits;
    for (int bit = 0; bit < 16; bit++) {
        if (changed & (1 << bit)) {
            scpi::reg_set_oper_isum_bit(powerChannelIndex, 1 << bit, (state.oper_bits & (1 << bit)) != 0);
        }
    }
    operBits = state.oper_bits;

    // events (D11)
    while (eventsRead != eventsWrite) {
        uint16_t event = events[eventsRead % EVENTS_SIZE];
        eventsRead++;

        int16_t eventId;
        if (event == BB3P_POWER_EVENT_OVP_TRIPPED) {
            eventId = event_queue::EVENT_ERROR_CH_OVP_TRIPPED;
        } else if (event == BB3P_POWER_EVENT_OCP_TRIPPED) {
            eventId = event_queue::EVENT_ERROR_CH_OCP_TRIPPED;
        } else if (event == BB3P_POWER_EVENT_OPP_TRIPPED) {
            eventId = event_queue::EVENT_ERROR_CH_OPP_TRIPPED;
        } else if (event == BB3P_POWER_EVENT_REMOTE_SENSE_REVERSE_POLARITY) {
            eventId = event_queue::EVENT_ERROR_CH_REMOTE_SENSE_REVERSE_POLARITY_DETECTED;
        } else {
            continue;
        }
        event_queue::pushChannelEvent(eventId, powerChannelIndex);
        onProtectionTripped();
    }
}

////////////////////////////////////////////////////////////////////////////////
// Function generator: while the U or I resource is in the function generator
// (trigger mode FUNC), its waveform parameters are kept in sync with the
// module fields. Changed in the function generator (page, SCPI FUNC:...) -
// sent to the module, changed by the module (its SCPI commands) - copied to
// the function generator.

static float *getWaveformParameter(function_generator::WaveformParameters *waveformParameters, int parameterIndex) {
    switch (parameterIndex) {
    case 1: return &waveformParameters->frequency;
    case 2: return &waveformParameters->phaseShift;
    case 3: return &waveformParameters->amplitude;
    case 4: return &waveformParameters->offset;
    case 5: return &waveformParameters->dutyCycle;
    }
    return nullptr;
}

static float getWaveformParameterValue(function_generator::WaveformParameters *waveformParameters, int parameterIndex) {
    float *parameter = getWaveformParameter(waveformParameters, parameterIndex);
    return parameter ? *parameter : (float)waveformParameters->waveform;
}

static void setWaveformParameterValue(function_generator::WaveformParameters *waveformParameters, int parameterIndex, float value) {
    float *parameter = getWaveformParameter(waveformParameters, parameterIndex);
    if (parameter) {
        *parameter = value;
    } else {
        waveformParameters->waveform = (function_generator::Waveform)(int)value;
    }
}

void ModulePowerChannel::syncFunctionGeneratorParameters() {
    GenericModule *module = getModule();

    // trigger mode changed (e.g. by the module SCPI commands or pages): the
    // resource is added to or removed from the function generator
    for (int resourceIndex = 0; resourceIndex < 2; resourceIndex++) {
        int triggerMode = (int)power_channels::getTriggerMode(powerChannelIndex, resourceIndex);
        if (triggerMode != triggerModeSeen[resourceIndex]) {
            triggerModeSeen[resourceIndex] = triggerMode;
            function_generator::onTriggerModeChanged(channelAddress, resourceIndex, (TriggerMode)triggerMode, nullptr);
        }
    }

    for (int resourceIndex = 0; resourceIndex < 2; resourceIndex++) {
        auto waveformParameters = function_generator::getWaveformParameters(channelAddress, resourceIndex);
        if (!waveformParameters) {
            funcResourcePresent[resourceIndex] = false;
            continue;
        }

        int firstSetting = resourceIndex == 0 ? power_channels::SETTING_U_FUNC_WAVEFORM : power_channels::SETTING_I_FUNC_WAVEFORM;

        for (int parameterIndex = 0; parameterIndex < 6; parameterIndex++) {
            int fieldIndex = getSettingFieldIndex((power_channels::Setting)(firstSetting + parameterIndex));
            if (fieldIndex == -1) {
                continue;
            }

            float moduleValue = module->getDibField(fieldIndex).toFloat();

            if (!funcResourcePresent[resourceIndex]) {
                // just added to the function generator: the parameters of
                // the module
                setWaveformParameterValue(waveformParameters, parameterIndex, moduleValue);
                funcParametersSent[resourceIndex][parameterIndex] = moduleValue;
                continue;
            }

            float localValue = getWaveformParameterValue(waveformParameters, parameterIndex);
            if (localValue != funcParametersSent[resourceIndex][parameterIndex]) {
                funcParametersSent[resourceIndex][parameterIndex] = localValue;
                module->setDibField(fieldIndex, Value(localValue, VALUE_TYPE_FLOAT));
            } else if (moduleValue != funcParametersSent[resourceIndex][parameterIndex]) {
                funcParametersSent[resourceIndex][parameterIndex] = moduleValue;
                setWaveformParameterValue(waveformParameters, parameterIndex, moduleValue);
            }
        }

        funcResourcePresent[resourceIndex] = true;
    }
}

////////////////////////////////////////////////////////////////////////////////

// max points in one BB3P_FIELD_TAG_POWER_LIST_POINTS field, it must fit in
// the frame (256 bytes in the simulator)
#define LIST_POINTS_PER_FIELD 8

// Sends the requested steps of the lists (kept on BB3+, see list_program.cpp)
// to the module.
void ModulePowerChannel::sendListPoints() {
    uint16_t voltageListLength, currentListLength, dwellListLength;
    float *voltageList = list::getVoltageList(powerChannelIndex, &voltageListLength);
    float *currentList = list::getCurrentList(powerChannelIndex, &currentListLength);
    float *dwellList = list::getDwellList(powerChannelIndex, &dwellListLength);
    if (voltageListLength == 0 || currentListLength == 0 || dwellListLength == 0) {
        return;
    }

    uint32_t numSteps = MAX(MAX(voltageListLength, currentListLength), dwellListLength);
    uint16_t count = list::getListCount(powerChannelIndex);

    float maxCurrent = 0;
    for (uint16_t j = 0; j < currentListLength; j++) {
        if (j == 0 || currentList[j] > maxCurrent) {
            maxCurrent = currentList[j];
        }
    }

    auto getStep = [&](uint32_t step, float &u, float &i, float &dwell) {
        uint32_t it = step % numSteps;
        u = power_channels::roundValue(powerChannelIndex, UNIT_VOLT, voltageList[it % voltageListLength]);
        i = power_channels::roundValue(powerChannelIndex, UNIT_AMPER, currentList[it % currentListLength]);
        dwell = dwellList[it % dwellListLength];
    };

    uint32_t firstStep = listRequestFirstStep;
    uint32_t totalSteps = count == 0 ? 0 : count * numSteps;
    uint8_t numPoints = MIN(listRequestNumPoints.load(), (uint8_t)LIST_POINTS_PER_FIELD);
    if (totalSteps != 0 && firstStep + numPoints > totalSteps) {
        numPoints = firstStep < totalSteps ? (uint8_t)(totalSteps - firstStep) : 0;
    }

    uint8_t data[4 + 5 * 4 + 4 + 1 + LIST_POINTS_PER_FIELD * 3 * 4];
    uint8_t *p = data;
    auto putU32 = [&](uint32_t v) { memcpy(p, &v, sizeof(v)); p += sizeof(v); };
    auto putF32 = [&](float v) { memcpy(p, &v, sizeof(v)); p += sizeof(v); };

    float u, i, dwell;
    putU32(totalSteps);
    putF32(maxCurrent);
    getStep(0, u, i, dwell);
    putF32(u);
    putF32(i);
    getStep(numSteps - 1, u, i, dwell);
    putF32(u);
    putF32(i);
    putU32(firstStep);
    *p++ = numPoints;
    for (uint8_t j = 0; j < numPoints; j++) {
        getStep(firstStep + j, u, i, dwell);
        putF32(u);
        putF32(i);
        putF32(dwell);
    }

    getModule()->sendChannelField(channelAddress.subchannelIndex, BB3P_FIELD_TAG_POWER_LIST_POINTS, data, (uint32_t)(p - data));
}

} // namespace dib_generic
} // namespace eez
