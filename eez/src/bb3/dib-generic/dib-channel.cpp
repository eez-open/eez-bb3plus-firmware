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

#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/event_queue.h>
#include <bb3/scpi/regs.h>
#include <bb3/psu/gui/psu.h>
#include <bb3/psu/gui/edit_mode.h>
#include <bb3/gui/document.h>

#include "dib-generic.h"
#include "dib-channel.h"

namespace eez {

using namespace psu;

namespace dib_generic {

#define CURRENT_WHEN_CHANNEL_IS_OFF 0.002f
#define SIGNIFICANT_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF 0.1f
#define ERROR_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF 40.0f

enum {
    IO_BIT_OUT_OUTPUT_ENABLE, // implemented
    IO_BIT_OUT_REMOTE_SENSE, // implemented
    IO_BIT_OUT_REMOTE_PROGRAMMING, // implemented
    IO_BIT_OUT_CURRENT_RANGE_50MA, // implemented
    IO_BIT_OUT_CURRENT_RANGE_5A, // implemented
    IO_BIT_OUT_OVP_ENABLE, // implemented
    IO_BIT_OUT_OE_UNCOUPLED_LED,
    IO_BIT_OUT_OE_COUPLED_LED
};
////////////////////////////////////////////////////////////////////////////////

PowerChannelSync::PowerChannelSync(GenericPowerChannel &powerChannel) : channel(powerChannel) {
}

void PowerChannelSync::init() {
    m_outputFlags = 0;
    m_PWRGOOD = true;
    m_uSetDac = 0;
    m_iSetDac = 0;

    // same as the module state after reset, so nothing needs to be sent
    memset(&m_uOutputValue, 0, sizeof(m_uOutputValue));
    m_uOutputValue.mode = BB3P_OUTPUT_VALUE_MODE_FIXED;
    memset(&m_iOutputValue, 0, sizeof(m_iOutputValue));
    m_iOutputValue.mode = BB3P_OUTPUT_VALUE_MODE_FIXED;
}

void PowerChannelSync::setOutputFlags(uint8_t outputFlags) {
    if (outputFlags != m_outputFlags) {
        m_outputFlags = outputFlags;
        printf("%d: out %d\n", dibSyncCnt, (int)m_outputFlags);
        sendField(BB3P_FIELD_TAG_POWER_FLAGS_OUTPUT, &m_outputFlags, sizeof(m_outputFlags));
    }
}

bool PowerChannelSync::isVoltageRampActive() { 
    return m_uOutputValue.mode == BB3P_OUTPUT_VALUE_MODE_RAMP; 
}

bool PowerChannelSync::isVoltageWaveformActive() { 
    return m_uOutputValue.mode == BB3P_OUTPUT_VALUE_MODE_WAVEFORM; 
};

void PowerChannelSync::setVoltage(float volt) {
    uint32_t voltDac = (uint32_t)eez::remap(volt, channel.params.U_MIN, (float)channel.params.DAC_MIN, channel.params.U_MAX, (float)channel.params.DAC_MAX);
    setDacVoltage(voltDac);
}

void PowerChannelSync::setDacVoltage(uint32_t volt_dac) {
    printf("%d: volt %d\n", dibSyncCnt, (int)volt_dac);
    setFixedOutputValue(BB3P_FIELD_TAG_POWER_U_OUTPUT, m_uOutputValue, volt_dac);
}

void PowerChannelSync::setVoltageRamp(float delay, float duration, float triggerLevel) {
    uint32_t voltDac = (uint32_t)(uint32_t)eez::remap(triggerLevel, channel.params.U_MIN, (float)channel.params.DAC_MIN, channel.params.U_MAX, (float)channel.params.DAC_MAX);
    setRampOutputValue(BB3P_FIELD_TAG_POWER_U_OUTPUT, m_uOutputValue, delay, duration, voltDac);
}

void PowerChannelSync::setVoltageWaveform(eez::function_generator::Waveform waveform, float frequency, float phaseShift, float amplitude, float offset, float dutyCycle) {
    // DCP405+ (like the BB3+ software function generator) evaluates every
    // waveform as offset_dac + amplitude_dac * f(phi) / 2. DC has f(phi) == 0,
    // so its absolute level (passed in "amplitude", see WaveformParameters/
    // initWaveformParameters) has to travel as the offset with amplitude 0,
    // otherwise it would evaluate to 0 instead of the requested level.
    bool isDc = waveform == eez::function_generator::WAVEFORM_DC;
    float effectiveAmplitude = isDc ? 0.0f : amplitude;
    float effectiveOffset = isDc ? amplitude : offset;

    uint32_t amplitudeDac = (uint32_t)(effectiveAmplitude * ((float)channel.params.DAC_MAX - (float)channel.params.DAC_MIN) / (channel.params.U_MAX - channel.params.U_MIN));
    uint32_t offsetDac = (uint32_t)eez::remap(effectiveOffset, channel.params.U_MIN, (float)channel.params.DAC_MIN, channel.params.U_MAX, (float)channel.params.DAC_MAX);

    setWaveformOutputValue(BB3P_FIELD_TAG_POWER_U_OUTPUT, m_uOutputValue, waveform, frequency, phaseShift, amplitudeDac, offsetDac, dutyCycle);
}

bool PowerChannelSync::isCurrentRampActive() {
    return m_iOutputValue.mode == BB3P_OUTPUT_VALUE_MODE_RAMP;
}

bool PowerChannelSync::isCurrentWaveformActive() {
    return m_iOutputValue.mode == BB3P_OUTPUT_VALUE_MODE_WAVEFORM;
};

void PowerChannelSync::setCurrent(float curr) {
    uint32_t currDac = (uint32_t)eez::remap(curr, channel.params.I_MIN, (float)channel.params.DAC_MIN, channel.getDualRangeMax(), (float)channel.params.DAC_MAX);
    setDacCurrent(currDac);
}

void PowerChannelSync::setDacCurrent(uint32_t curr_dac) {
    printf("%d: curr %d\n", dibSyncCnt, (int)curr_dac);
    setFixedOutputValue(BB3P_FIELD_TAG_POWER_I_OUTPUT, m_iOutputValue, curr_dac);
}

void PowerChannelSync::setCurrentRamp(float delay, float duration, float triggerLevel) {
    uint32_t currDac = (uint32_t)eez::remap(triggerLevel, channel.params.I_MIN, (float)channel.params.DAC_MIN, channel.getDualRangeMax(), (float)channel.params.DAC_MAX);
    setRampOutputValue(BB3P_FIELD_TAG_POWER_I_OUTPUT, m_iOutputValue, delay, duration, currDac);
}

void PowerChannelSync::setCurrentWaveform(eez::function_generator::Waveform waveform, float frequency, float phaseShift, float amplitude, float offset, float dutyCycle) {
    // See the comment in setVoltageWaveform: DC's absolute level travels as
    // the offset (with amplitude 0), matching how the formula is evaluated.
    bool isDc = waveform == eez::function_generator::WAVEFORM_DC;
    float effectiveAmplitude = isDc ? 0.0f : amplitude;
    float effectiveOffset = isDc ? amplitude : offset;

    uint32_t amplitudeDac = (uint32_t)(effectiveAmplitude * ((float)channel.params.DAC_MAX - (float)channel.params.DAC_MIN) / (channel.getDualRangeMax() - channel.params.I_MIN));
    uint32_t offsetDac = (uint32_t)eez::remap(effectiveOffset, channel.params.I_MIN, (float)channel.params.DAC_MIN, channel.getDualRangeMax(), (float)channel.params.DAC_MAX);

    setWaveformOutputValue(BB3P_FIELD_TAG_POWER_I_OUTPUT, m_iOutputValue, waveform, frequency, phaseShift, amplitudeDac, offsetDac, dutyCycle);
}

void PowerChannelSync::setFixedOutputValue(uint16_t tag, BB3P_OutputValue &outputValue, uint32_t value_dac) {
    if (
        outputValue.mode != BB3P_OUTPUT_VALUE_MODE_FIXED ||
        outputValue.fixed.value_dac != value_dac
    ) {
        memset(&outputValue, 0, sizeof(outputValue));
        outputValue.mode = BB3P_OUTPUT_VALUE_MODE_FIXED;
        outputValue.fixed.value_dac = value_dac;
        sendField(tag, &outputValue, sizeof(outputValue));
    }
}

void PowerChannelSync::setRampOutputValue(uint16_t tag, BB3P_OutputValue &outputValue, float delay, float duration, uint32_t value_dac) {
    if (
        outputValue.mode != BB3P_OUTPUT_VALUE_MODE_RAMP || 
        outputValue.ramp.delay != delay ||
        outputValue.ramp.duration != duration ||
        outputValue.ramp.value_dac != value_dac
    ) {
        memset(&outputValue, 0, sizeof(outputValue));
        outputValue.mode = BB3P_OUTPUT_VALUE_MODE_RAMP;
        outputValue.ramp.delay = delay;
        outputValue.ramp.duration = duration;
        outputValue.ramp.value_dac = value_dac;
        sendField(tag, &outputValue, sizeof(outputValue));
    }
}

void PowerChannelSync::setWaveformOutputValue(uint16_t tag, BB3P_OutputValue &outputValue, eez::function_generator::Waveform waveform, float frequency, float phaseShift, uint32_t amplitude_dac, uint32_t offset_dac, float dutyCycle) {
    if (
        outputValue.mode != BB3P_OUTPUT_VALUE_MODE_WAVEFORM ||
        outputValue.waveform.frequency != frequency ||
        outputValue.waveform.phaseShift != phaseShift ||
        outputValue.waveform.amplitude_dac != amplitude_dac ||
        outputValue.waveform.offset_dac != offset_dac ||
        outputValue.waveform.dutyCycle != dutyCycle
    ) {
        // BB3P_WAVEFORM_... values are the same as function_generator::Waveform
        memset(&outputValue, 0, sizeof(outputValue));
        outputValue.mode = BB3P_OUTPUT_VALUE_MODE_WAVEFORM;
        outputValue.waveform.waveform = (uint32_t)waveform;
        outputValue.waveform.frequency = frequency;
        outputValue.waveform.phaseShift = phaseShift;
        outputValue.waveform.amplitude_dac = amplitude_dac;
        outputValue.waveform.offset_dac = offset_dac;
        outputValue.waveform.dutyCycle = dutyCycle;
        sendField(tag, &outputValue, sizeof(outputValue));
    }
}

void PowerChannelSync::sendField(uint16_t tag, const void *value, uint32_t valueLength) {
    if (channel.isModuleOwned()) {
        // the module doesn't take the DAC values and the output flags
        return;
    }
    GenericModule *module = (GenericModule *)g_slots[channel.channelAddress.slotIndex];
    module->sendChannelField(channel.channelAddress.subchannelIndex, tag, value, valueLength);
}


////////////////////////////////////////////////////////////////////////////////

GenericPowerChannel::GenericPowerChannel(uint8_t slotIndex, uint8_t powerChannelIndex, uint8_t subchannelIndex, const PowerChannelMetadata *metadata_)
    : PowerChannel(slotIndex, powerChannelIndex, subchannelIndex), metadata(metadata_), sync(*this)
{
    sync.init();

    channelHistory = new ChannelHistory(*this);
}

void GenericPowerChannel::queueFields() {
    if (isModuleOwned()) {
        // the module uses the absolute channel index in the errors (CHn
        // fault detected, ...), it is sent periodically so the module gets
        // it also after its restart
        uint32_t now = millis();
        if (moduleChannelIndexSentMs == 0 || now - moduleChannelIndexSentMs >= 1000) {
            moduleChannelIndexSentMs = now == 0 ? 1 : now;
            uint8_t index = (uint8_t)powerChannelIndex;
            GenericModule *module = (GenericModule *)g_slots[channelAddress.slotIndex];
            module->sendChannelField(channelAddress.subchannelIndex, BB3P_FIELD_TAG_POWER_CHANNEL_INDEX, &index, sizeof(index));
        }

        if (listRequestPending.exchange(false)) {
            sendListPoints();
        }
        return;
    }

    uint8_t outputFlags = 0;
    
    if (testBit(IO_BIT_OUT_OUTPUT_ENABLE)) {
        outputFlags |= BB3P_POWER_FLAG_OUTPUT_OE;
    } else {
        outputFlags &= ~BB3P_POWER_FLAG_OUTPUT_OE;
    }

    if (testBit(IO_BIT_OUT_CURRENT_RANGE_50MA)) {
        outputFlags |= BB3P_POWER_FLAG_OUTPUT_CURRENT_RANGE;
    } else {
        outputFlags &= ~BB3P_POWER_FLAG_OUTPUT_CURRENT_RANGE;
    }

    if (testBit(IO_BIT_OUT_OVP_ENABLE)) {
        outputFlags |= BB3P_POWER_FLAG_OUTPUT_OVP_EN;
    } else {
        outputFlags &= ~BB3P_POWER_FLAG_OUTPUT_OVP_EN;
    }

    if (testBit(IO_BIT_OUT_REMOTE_SENSE)) {
        outputFlags |= BB3P_POWER_FLAG_OUTPUT_REMOTE_SENSE;
    } else {
        outputFlags &= ~BB3P_POWER_FLAG_OUTPUT_REMOTE_SENSE;
    }
    
    if (testBit(IO_BIT_OUT_REMOTE_PROGRAMMING)) {
        outputFlags |= BB3P_POWER_FLAG_OUTPUT_REMOTE_PROGRAMMING;
    } else {
        outputFlags &= ~BB3P_POWER_FLAG_OUTPUT_REMOTE_PROGRAMMING;
    }

    // TODO

    sync.setOutputFlags(outputFlags);
}

// value points to the field value, after the channel index
void GenericPowerChannel::onFieldReceived(uint16_t tag, const uint8_t *value, uint32_t valueLength) {
    if (tag == BB3P_FIELD_TAG_POWER_STATE) {
        if (readFieldValue(value, valueLength, moduleState)) {
            moduleStateReceived = true;
        }
    } else if (tag == BB3P_FIELD_TAG_POWER_EVENT) {
        uint16_t event;
        if (readFieldValue(value, valueLength, event)) {
            uint32_t write = moduleEventsWrite;
            if (write - moduleEventsRead < MODULE_EVENTS_SIZE) {
                moduleEvents[write % MODULE_EVENTS_SIZE] = event;
                moduleEventsWrite = write + 1;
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
    } else if (tag == BB3P_FIELD_TAG_POWER_FLAGS_INPUT) {
        uint8_t flagsInput;
        if (!readFieldValue(value, valueLength, flagsInput)) {
            return;
        }
        sync.m_CV_ACTIVE = (flagsInput & BB3P_POWER_FLAG_INPUT_CV_ACTIVE) != 0U;
        sync.m_CC_ACTIVE = (flagsInput & BB3P_POWER_FLAG_INPUT_CC_ACTIVE) != 0U;
        sync.m_PWRGOOD = (flagsInput & BB3P_POWER_FLAG_INPUT_PWRGOOD) != 0U;
        sync.m_RPOL = (flagsInput & BB3P_POWER_FLAG_INPUT_RSENSE_ERR) != 0U;
    } else if (tag == BB3P_FIELD_TAG_POWER_U_MON) {
        readFieldValue(value, valueLength, sync.m_uMon);
    } else if (tag == BB3P_FIELD_TAG_POWER_I_MON) {
        readFieldValue(value, valueLength, sync.m_iMon);
    } else if (tag == BB3P_FIELD_TAG_POWER_U_MON_DAC) {
        readFieldValue(value, valueLength, sync.m_uMonDac);
    } else if (tag == BB3P_FIELD_TAG_POWER_I_MON_DAC) {
        readFieldValue(value, valueLength, sync.m_iMonDac);
    } else if (tag == BB3P_FIELD_TAG_POWER_U_SET_DAC) {
        readFieldValue(value, valueLength, sync.m_uSetDac);
    } else if (tag == BB3P_FIELD_TAG_POWER_I_SET_DAC) {
        readFieldValue(value, valueLength, sync.m_iSetDac);
    }
}

template <typename T>
bool GenericPowerChannel::readFieldValue(const uint8_t *value, uint32_t valueLength, T &result) {
    if (valueLength != sizeof(T)) {
        printf("CH%d invalid DIB module field length: %u\n", powerChannelIndex + 1, (unsigned)valueLength);
        return false;
    }
    memcpy(&result, value, sizeof(T));
    return true;
}

void GenericPowerChannel::getParams(uint16_t moduleRevision) {
    params.features = metadata->FEATURES;

    params.U_MIN = metadata->U_MIN;
    params.U_DEF = metadata->U_DEF;
    params.U_MAX = metadata->U_MAX;

    params.U_MIN_STEP = metadata->U_MIN_STEP;
    params.U_DEF_STEP = metadata->U_DEF_STEP;
    params.U_MAX_STEP = metadata->U_MAX_STEP;

    params.I_MIN = metadata->I_MIN;
    params.I_DEF = metadata->I_DEF;
    params.I_MAX = metadata->I_MAX;

    params.I_MON_MIN = metadata->I_MON_MIN;

    params.I_MIN_STEP = metadata->I_MIN_STEP;
    params.I_DEF_STEP = metadata->I_DEF_STEP;
    params.I_MAX_STEP = metadata->I_MAX_STEP;

    params.I_LOW_RANGE_MAX = metadata->I_LOW_RANGE_MAX;

    params.U_CAL_NUM_POINTS = copyCalPoints(metadata->U_CAL_POINTS, U_CAL_POINTS);
    params.U_CAL_POINTS = U_CAL_POINTS;
    params.U_CAL_I_SET = metadata->U_CAL_I_SET;

    params.I_CAL_NUM_POINTS = copyCalPoints(metadata->I_CAL_POINTS, I_CAL_POINTS);
    params.I_CAL_POINTS = I_CAL_POINTS;
    params.I_CAL_U_SET = metadata->I_CAL_U_SET;

    params.I_LOW_RANGE_CAL_NUM_POINTS = copyCalPoints(metadata->I_LOW_RANGE_CAL_POINTS, I_LOW_RANGE_CAL_POINTS);
    params.I_LOW_RANGE_CAL_POINTS = I_LOW_RANGE_CAL_POINTS;
    params.I_LOW_RANGE_CAL_U_SET = metadata->I_LOW_RANGE_CAL_U_SET;

    params.OVP_DEFAULT_STATE = metadata->PROTECTION_DEFAULT_STATE & OVP_DEFAULT_STATE ? true : false;
    params.OVP_MIN_DELAY = metadata->OVP_MIN_DELAY;
    params.OVP_DEFAULT_DELAY = metadata->OVP_DEFAULT_DELAY;
    params.OVP_MAX_DELAY = metadata->OVP_MAX_DELAY;

    params.OCP_DEFAULT_STATE = metadata->PROTECTION_DEFAULT_STATE & OCP_DEFAULT_STATE ? true : false;
    params.OCP_MIN_DELAY = metadata->OCP_MIN_DELAY;
    params.OCP_DEFAULT_DELAY = metadata->OCP_DEFAULT_DELAY;
    params.OCP_MAX_DELAY = metadata->OCP_MAX_DELAY;

    params.OPP_DEFAULT_STATE = metadata->PROTECTION_DEFAULT_STATE & OPP_DEFAULT_STATE ? true : false;
    params.OPP_MIN_DELAY = metadata->OPP_MIN_DELAY;
    params.OPP_DEFAULT_DELAY = metadata->OPP_DEFAULT_DELAY;
    params.OPP_MAX_DELAY = metadata->OPP_MAX_DELAY;
    params.OPP_MIN_LEVEL = metadata->OPP_MIN_LEVEL;
    params.OPP_DEFAULT_LEVEL = metadata->OPP_DEFAULT_LEVEL;

    params.PTOT = metadata->PTOT;

    params.U_RESOLUTION = metadata->U_RESOLUTION;
    params.U_RESOLUTION_DURING_CALIBRATION = metadata->U_RESOLUTION_DURING_CALIBRATION;
    params.I_RESOLUTION = metadata->I_RESOLUTION;
    params.I_RESOLUTION_DURING_CALIBRATION = metadata->I_RESOLUTION_DURING_CALIBRATION;
    params.I_LOW_RESOLUTION = metadata->I_LOW_RESOLUTION;
    params.I_LOW_RESOLUTION_DURING_CALIBRATION = metadata->I_LOW_RESOLUTION_DURING_CALIBRATION;
    params.P_RESOLUTION = metadata->P_RESOLUTION;

    params.VOLTAGE_GND_OFFSET = metadata->VOLTAGE_GND_OFFSET;
    params.CURRENT_GND_OFFSET = metadata->CURRENT_GND_OFFSET;

    params.CALIBRATION_DATA_TOLERANCE_PERCENT = metadata->CALIBRATION_DATA_TOLERANCE_PERCENT;

    params.CALIBRATION_MID_TOLERANCE_PERCENT = metadata->CALIBRATION_MID_TOLERANCE_PERCENT;

    params.MON_REFRESH_RATE_MS = metadata->MON_REFRESH_RATE_MS;

    params.U_RAMP_DURATION_MIN_VALUE = metadata->U_RAMP_DURATION_MIN_VALUE;

    params.OCP_TRIP_LEVEL_PERCENT = metadata->OCP_TRIP_LEVEL_PERCENT;
    params.OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE = metadata->OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE;
    params.OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE = metadata->OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE;

    params.DAC_MIN = 0;
    params.DAC_MAX = 65535;
}

unsigned int GenericPowerChannel::copyCalPoints(const ListOfFundamentalType<float> &list, float *points) {
    unsigned int numPoints = list.count < MAX_CALIBRATION_POINTS ? list.count : MAX_CALIBRATION_POINTS;
    for (unsigned int i = 0; i < numPoints; i++) {
        points[i] = list[i];
    }
    return numPoints;
}

void GenericPowerChannel::init() {
}

// Per channel part of the module test, returns false on failure.
bool GenericPowerChannel::test() {
    if (!channel_dispatcher::isModuleEnabled(channelAddress.slotIndex)) {
        return true;
    }

    // slot declared in error because of communication failures
    GenericModule *module = (GenericModule *)g_slots[channelAddress.slotIndex];
    if (module->comm.slotInError) {
        channel_dispatcher::setTestResult(channelAddress.slotIndex, TEST_FAILED);
        return false;
    }

    channel_dispatcher::setTestResult(channelAddress.slotIndex, TEST_NONE);

    flags.powerOk = 1;

    doRemoteSensingEnable(false);
    doRemoteProgrammingEnable(false);

    channel_dispatcher::setTestResult(channelAddress.slotIndex, TEST_OK);

    if (getTestResult() == TEST_OK) {
        if (!temp_sensor::sensors[temp_sensor::CH1 + powerChannelIndex].test()) {
            channel_dispatcher::setTestResult(channelAddress.slotIndex, TEST_FAILED);
        }
    }

    return temp_sensor::sensors[temp_sensor::CH1 + powerChannelIndex].test();
}

void GenericPowerChannel::tickSpecific() {
    if (isModuleOwned()) {
        moduleOwnedTick();
        return;
    }

    updateFunctionGeneratorOutput();

    if (!sync.m_PWRGOOD) {
        DebugTrace("Ch%d PWRGOOD bit changed to 0\n", powerChannelIndex + 1);
        generateChannelError(SCPI_ERROR_CH1_FAULT_DETECTED, powerChannelIndex);
        powerDownOnlyPowerChannels();
        return;
    }

    float uLastMon = remap(sync.m_uMon, 0, params.U_MIN, (1 << 23) - 1, params.U_MAX);
    onAdcData(ADC_DATA_TYPE_U_MON, uLastMon);

    float iLastMon = remap(sync.m_iMon, 0, params.I_MIN, (1 << 23) - 1, params.I_MAX);
    onAdcData(ADC_DATA_TYPE_I_MON, iLastMon);

    m_uLastMonDac = remap(sync.m_uMonDac, 0, params.U_MIN, (1 << 23) - 1, params.U_MAX);
    onAdcData(ADC_DATA_TYPE_U_MON_DAC, m_uLastMonDac);
    
    m_iLastMonDac = remap(sync.m_iMonDac, 0, params.I_MIN, (1 << 23) - 1, params.I_MAX);
    onAdcData(ADC_DATA_TYPE_I_MON_DAC, m_iLastMonDac);

    // While the module executes a ramp or waveform, the DAC values it reports
    // are the actual U set and I set. Set u.set/i.set directly, going through
    // setVoltage/setCurrent would send a FIXED command and stop the ramp/waveform.
    if (sync.isVoltageRampActive() || sync.isVoltageWaveformActive()) {
        u.set = remap((float)sync.m_uSetDac, (float)params.DAC_MIN, params.U_MIN, (float)params.DAC_MAX, params.U_MAX);
    }
    if (sync.isCurrentRampActive() || sync.isCurrentWaveformActive()) {
        i.set = remap((float)sync.m_iSetDac, (float)params.DAC_MIN, params.I_MIN, (float)params.DAC_MAX, getDualRangeMax());
    }

    if (powerChannelIndex < 2 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        unsigned cvMode = isInCvMode() ? 1 : 0;
        if (cvMode != flags.cvMode) {
            restoreVoltageToValueBeforeBalancing(psu::PowerChannel::get(powerChannelIndex == 0 ? 1 : 0));
        }
    }

    if (powerChannelIndex < 2 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        unsigned ccMode = isInCcMode() ? 1 : 0;
        if (ccMode != flags.ccMode) {
            restoreCurrentToValueBeforeBalancing(psu::PowerChannel::get(powerChannelIndex == 0 ? 1 : 0));
        }
    }
}

unsigned GenericPowerChannel::getRPol() {
    if (isModuleOwned()) {
        return (moduleState.flags & BB3P_POWER_STATE_RPOL) ? 1 : 0;
    }
    return sync.m_RPOL;
}

bool GenericPowerChannel::isOvpEnabled() {
    return prot_conf.flags.u_state ? true : false;
}

bool GenericPowerChannel::isHwOvpEnabled() {
    return isOvpEnabled() && prot_conf.flags.u_type && !flags.rprogEnabled;
}

bool GenericPowerChannel::isInCcMode() {
    if (isModuleOwned()) {
        return (moduleState.flags & BB3P_POWER_STATE_CC) != 0;
    }
    return sync.m_CC_ACTIVE;
}

bool GenericPowerChannel::isInCvMode() {
    if (isModuleOwned()) {
        return (moduleState.flags & BB3P_POWER_STATE_CV) != 0;
    }
    return sync.m_CV_ACTIVE;
}

void GenericPowerChannel::setOutputEnable(bool enable) {
    if (isModuleOwned()) {
        // sent to the module by moduleOwnedTick()
        return;
    }

    if (enable) {
        // OE
        changeBit(IO_BIT_OUT_OVP_ENABLE, false);
        changeBit(IO_BIT_OUT_OUTPUT_ENABLE, true);
        
        // DAC
        //   ramp::executionStart() (psu/ramp.cpp) runs earlier in this same
        //   trigger-start call and, for a hardware ramp, already put this
        //   resource's OutputValue into RAMP mode via sync.setVoltageRamp()/
        //   setCurrentRamp(). Don't stomp that with a FIXED command at the
        //   (already-armed) set point here - DCP405+ would never see the
        //   ramp at all, just jump straight to the target value.
        if (!sync.isVoltageRampActive()) {
            sync.setVoltage(uSet);
        }
        if (!sync.isCurrentRampActive()) {
            sync.setCurrent(iSet);
        }

        // Current range
        doSetCurrentRange();
        
        // OVP
        changeBit(IO_BIT_OUT_OVP_ENABLE, true);
    } else {
        // OVP
        if (isHwOvpEnabled()) {
            // OVP has to be disabled before OE deactivation
            changeBit(IO_BIT_OUT_OVP_ENABLE, false);
        }

        // DAC
        sync.setDacVoltage(0);

        sync.setCurrent(getCalibratedCurrent(CURRENT_WHEN_CHANNEL_IS_OFF)); // set 1.0 mA to prevent both CC and CV leds on when channel is off

        // OE
        changeBit(IO_BIT_OUT_OUTPUT_ENABLE, false);

        u.resetMonValues();
        i.resetMonValues();

        // Current range
        doSetCurrentRange();
    }

    if (powerChannelIndex == 0 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        changeBit(IO_BIT_OUT_OE_UNCOUPLED_LED, false);
        changeBit(IO_BIT_OUT_OE_COUPLED_LED, enable);
    } else if (powerChannelIndex == 1 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        changeBit(IO_BIT_OUT_OE_UNCOUPLED_LED, false);
        changeBit(IO_BIT_OUT_OE_COUPLED_LED, false);
    } else if (powerChannelIndex == 0 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        changeBit(IO_BIT_OUT_OE_UNCOUPLED_LED, false);
        changeBit(IO_BIT_OUT_OE_COUPLED_LED, enable);
    } else if (powerChannelIndex == 1 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        changeBit(IO_BIT_OUT_OE_UNCOUPLED_LED, false);
        changeBit(IO_BIT_OUT_OE_COUPLED_LED, false);
    } else if (powerChannelIndex < 2 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SPLIT_RAILS) {
        changeBit(IO_BIT_OUT_OE_UNCOUPLED_LED, false);
        changeBit(IO_BIT_OUT_OE_COUPLED_LED, enable);
    } else if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_COMMON_GND) {
        changeBit(IO_BIT_OUT_OE_UNCOUPLED_LED, false);
        changeBit(IO_BIT_OUT_OE_COUPLED_LED, enable);
    } else {
        changeBit(IO_BIT_OUT_OE_UNCOUPLED_LED, enable);
        changeBit(IO_BIT_OUT_OE_COUPLED_LED, false);
    }

    restoreVoltageToValueBeforeBalancing(*this);
    restoreCurrentToValueBeforeBalancing(*this);
}

void GenericPowerChannel::setRemoteSense(bool enable) {
    if (isModuleOwned()) {
        return;
    }
    changeBit(IO_BIT_OUT_REMOTE_SENSE, enable);
}

void GenericPowerChannel::setRemoteProgramming(bool enable) {
    if (isModuleOwned()) {
        return;
    }
    changeBit(IO_BIT_OUT_REMOTE_PROGRAMMING, enable);
}

void GenericPowerChannel::setDacVoltage(uint16_t value) {
    sync.setDacVoltage(value);
}

void GenericPowerChannel::setDacVoltageFloat(float value) {
    uSet = value;

    if (testBit(IO_BIT_OUT_OUTPUT_ENABLE)) {
        sync.setVoltage(value);
    } else {
        sync.setDacVoltage(0);
    }

    if (!valueBalancing) {
        uBeforeBalancing = NAN;
        restoreCurrentToValueBeforeBalancing(*this);
    }
}

void GenericPowerChannel::setDacCurrent(uint16_t value) {
    sync.setDacCurrent(value);
}

void GenericPowerChannel::setDacCurrentFloat(float value) {
    iSet = value;

    if (testBit(IO_BIT_OUT_OUTPUT_ENABLE)) {
        sync.setCurrent(value);
    }

    if (!valueBalancing) {
        iBeforeBalancing = NAN;
        restoreVoltageToValueBeforeBalancing(*this);
    }
}

bool GenericPowerChannel::hasHardwareOutputRamp() {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
    return true;
#else
    return false;
#endif
}

void GenericPowerChannel::setVoltageRamp(float delay, float duration, float triggerLevel) {
    sync.setVoltageRamp(delay, duration, triggerLevel);
}

void GenericPowerChannel::setCurrentRamp(float delay, float duration, float triggerLevel) {
    sync.setCurrentRamp(delay, duration, triggerLevel);
}

bool GenericPowerChannel::hasHardwareOutputWaveform() {
    return true;
}

// Called every tick from tickSpecific(). While the function generator is
// active for this channel's U or I resource, hand the waveform parameters
// off to the DCP405+ onboard MCU (OUTPUT_VALUE_MODE_WAVEFORM) instead of
// computing and setting a new DAC value on every tick. When the function
// generator stops (or the resource's trigger mode changes away from it),
// switch back to a fixed value equal to the last commanded set point.
void GenericPowerChannel::updateFunctionGeneratorOutput() {
    if (!hasHardwareOutputWaveform()) {
        return;
    }

    // Mirrors setDacVoltageFloat/setDacCurrentFloat: while the channel's
    // output is off the DAC must stay pinned to 0, not follow the waveform
    // or the last commanded set point.
    bool outputEnabled = testBit(IO_BIT_OUT_OUTPUT_ENABLE);

    bool uWaveformActive = false;
    if (outputEnabled && function_generator::isActive() && channel_dispatcher::getVoltageTriggerMode(channelAddress) == TRIGGER_MODE_FUNCTION_GENERATOR) {
        auto waveformParameters = function_generator::getWaveformParameters(channelAddress, 0);
        if (waveformParameters) {
            sync.setVoltageWaveform(waveformParameters->waveform, waveformParameters->frequency, waveformParameters->phaseShift, waveformParameters->amplitude, waveformParameters->offset, waveformParameters->dutyCycle);
            uWaveformActive = true;
        }
    }
    if (!uWaveformActive && sync.isVoltageWaveformActive()) {
        if (outputEnabled) {
            sync.setVoltage(uSet);
        } else {
            sync.setDacVoltage(0);
        }
    }

    bool iWaveformActive = false;
    if (outputEnabled && function_generator::isActive() && channel_dispatcher::getCurrentTriggerMode(channelAddress) == TRIGGER_MODE_FUNCTION_GENERATOR) {
        auto waveformParameters = function_generator::getWaveformParameters(channelAddress, 1);
        if (waveformParameters) {
            sync.setCurrentWaveform(waveformParameters->waveform, waveformParameters->frequency, waveformParameters->phaseShift, waveformParameters->amplitude, waveformParameters->offset, waveformParameters->dutyCycle);
            iWaveformActive = true;
        }
    }
    if (!iWaveformActive && sync.isCurrentWaveformActive() && outputEnabled) {
        // Mirrors setDacCurrentFloat: when disabled the current DAC is left
        // as-is (already pinned to CURRENT_WHEN_CHANNEL_IS_OFF by setOutputEnable),
        // not forced to 0 or to the last commanded set point.
        sync.setCurrent(iSet);
    }
}

void GenericPowerChannel::doSetCurrentRange() {
    if (isModuleOwned()) {
        return;
    }

    if (!hasSupportForCurrentDualRange()) {
        return;
    }

    if (isOutputEnabled() && !io_pins::isInhibited()) {
        if (flags.currentCurrentRange == 0) {
            // 5A
            changeBit(IO_BIT_OUT_CURRENT_RANGE_5A, true);
            changeBit(IO_BIT_OUT_CURRENT_RANGE_50MA, false);
        } else {
            // 50mA
            changeBit(IO_BIT_OUT_CURRENT_RANGE_50MA, true);
            changeBit(IO_BIT_OUT_CURRENT_RANGE_5A, false);
        }
    } else {
        changeBit(IO_BIT_OUT_CURRENT_RANGE_5A, true);
        changeBit(IO_BIT_OUT_CURRENT_RANGE_50MA, false);
    }
}

bool GenericPowerChannel::isVoltageBalanced() const {
    return !isNaN(uBeforeBalancing);
}

bool GenericPowerChannel::isCurrentBalanced() const {
    return !isNaN(iBeforeBalancing);
}

float GenericPowerChannel::getUSet() const {
    return isVoltageBalanced() ? uBeforeBalancing : u.set;
}

float GenericPowerChannel::getISet() const {
    return isCurrentBalanced() ? iBeforeBalancing : i.set;
}

void GenericPowerChannel::voltageBalancing(psu::PowerChannel &channel) {
    GenericPowerChannel &powerChannel = (GenericPowerChannel &)channel;
    if (isNaN(powerChannel.uBeforeBalancing)) {
        powerChannel.uBeforeBalancing = channel.u.set;
    }
    powerChannel.valueBalancing = true;

    channel.doSetVoltage(
        channel.roundChannelValue(
            UNIT_VOLT,
            (psu::PowerChannel::get(0).u.mon_last + psu::PowerChannel::get(1).u.mon_last) / 2
        )
    );

    powerChannel.valueBalancing = false;
}

void GenericPowerChannel::currentBalancing(psu::PowerChannel &channel) {
    GenericPowerChannel &powerChannel = (GenericPowerChannel &)channel;
    if (isNaN(powerChannel.iBeforeBalancing)) {
        powerChannel.iBeforeBalancing = channel.i.set;
    }
    powerChannel.valueBalancing = true;

    channel.doSetCurrent(
        channel.roundChannelValue(
            UNIT_AMPER,
            (psu::PowerChannel::get(0).i.mon_last + psu::PowerChannel::get(1).i.mon_last) / 2
        )
    );

    powerChannel.valueBalancing = false;
}

void GenericPowerChannel::restoreVoltageToValueBeforeBalancing(psu::PowerChannel &channel) {
    GenericPowerChannel &powerChannel = (GenericPowerChannel &)channel;
    if (!isNaN(powerChannel.uBeforeBalancing)) {
        // DebugTrace("Restore voltage to value before balancing: %f", uBeforeBalancing);
        channel.setVoltage(powerChannel.uBeforeBalancing);
        powerChannel.uBeforeBalancing = NAN;
    }
}

void GenericPowerChannel::restoreCurrentToValueBeforeBalancing(psu::PowerChannel &channel) {
    GenericPowerChannel &powerChannel = (GenericPowerChannel &)channel;
    if (!isNaN(powerChannel.iBeforeBalancing)) {
        // DebugTrace("Restore current to value before balancing: %f", index, iBeforeBalancing);
        channel.setCurrent(powerChannel.iBeforeBalancing);
        powerChannel.iBeforeBalancing = NAN;
    }
}

void GenericPowerChannel::getVoltageStepValues(StepValues *stepValues, bool calibrationMode) {
    static float values[] = { 0.005f, 0.025f, 0.1f, 0.5f, 1.0f  };
    static float calibrationModeValues[] = { 0.001f, 0.01f, 0.1f, 0.5f, 1.0f };
    stepValues->values = calibrationMode ? calibrationModeValues : values;
    stepValues->count = sizeof(values) / sizeof(float);
    stepValues->unit = UNIT_VOLT;

    stepValues->encoderSettings.accelerationEnabled = true;
    stepValues->encoderSettings.range = params.U_MAX;
    stepValues->encoderSettings.step = params.U_RESOLUTION;
    if (calibrationMode) {
        stepValues->encoderSettings.step /= 10.0f;
        stepValues->encoderSettings.range = stepValues->encoderSettings.step * 10.0f;
    }
    stepValues->encoderSettings.mode = psu::gui::edit_mode_step::g_dcpVoltageEncoderMode;
}

void GenericPowerChannel::setVoltageEncoderMode(EncoderMode encoderMode) {
    psu::gui::edit_mode_step::g_dcpVoltageEncoderMode = encoderMode;
}

void GenericPowerChannel::getCurrentStepValues(StepValues *stepValues, bool calibrationMode, bool highRange) {
    static float lowRangeValues[] = { 0.000005f, 0.000025f, 0.0001f, 0.0005f, 0.001f };
    static float calibrationModeLowRangeValues[] = { 0.000001f, 0.00001f, 0.0001f, 0.0005f, 0.001f };
    static float highRangeValues[] = { 0.0005f, 0.0025f, 0.01f, 0.05f, 0.1f };
    static float calibrationModeHighRangeValues[] = { 0.0001f, 0.001f, 0.01f, 0.05f, 0.1f };
    if (!highRange && flags.currentRangeSelectionMode == CURRENT_RANGE_SELECTION_ALWAYS_LOW) {
        stepValues->values = calibrationMode ? calibrationModeLowRangeValues : lowRangeValues;
        stepValues->count = sizeof(lowRangeValues) / sizeof(float);
    } else {
        stepValues->values = calibrationMode ? calibrationModeHighRangeValues : highRangeValues;
        stepValues->count = sizeof(highRangeValues) / sizeof(float);
    }
    stepValues->unit = UNIT_AMPER;

    stepValues->encoderSettings.accelerationEnabled = true;
    if (!highRange && flags.currentCurrentRange == 1) {
        stepValues->encoderSettings.range = params.I_LOW_RANGE_MAX;
        stepValues->encoderSettings.step = params.I_LOW_RESOLUTION;
    } else {
        stepValues->encoderSettings.range = params.I_MAX;
        stepValues->encoderSettings.step = params.I_RESOLUTION;
    }
    if (calibrationMode) {
        stepValues->encoderSettings.step /= 10.0f;
        stepValues->encoderSettings.range = stepValues->encoderSettings.step * 10.0f;
    }
    stepValues->encoderSettings.mode = psu::gui::edit_mode_step::g_dcpCurrentEncoderMode;
}

void GenericPowerChannel::setCurrentEncoderMode(EncoderMode encoderMode) {
    psu::gui::edit_mode_step::g_dcpCurrentEncoderMode = encoderMode;
}

void GenericPowerChannel::getPowerStepValues(StepValues *stepValues) {
    static float values[] = { 0.01f, 0.1f, 1.0f, 10.0f };
    stepValues->values = values;
    stepValues->count = sizeof(values) / sizeof(float);
    stepValues->unit = UNIT_WATT;

    stepValues->encoderSettings.accelerationEnabled = true;
    stepValues->encoderSettings.range = params.PTOT;
    stepValues->encoderSettings.step = params.P_RESOLUTION;
    stepValues->encoderSettings.mode = psu::gui::edit_mode_step::g_dcpPowerEncoderMode;
}

void GenericPowerChannel::setPowerEncoderMode(EncoderMode encoderMode) {
    psu::gui::edit_mode_step::g_dcpPowerEncoderMode = encoderMode;
}

bool GenericPowerChannel::isPowerLimitExceeded(float u, float i, int *err) {
    if (u * i > channel_dispatcher::getPowerLimit(this->channelAddress)) {
        if (err) {
            *err = SCPI_ERROR_POWER_LIMIT_EXCEEDED;
        }
        return true;
    }
    return false;
}

float GenericPowerChannel::readTemperature() {
    if (isModuleOwned() && moduleStateReceived && !isNaN(moduleState.temperature)) {
        return moduleState.temperature;
    }
    return 25.0f;
}

void GenericPowerChannel::dumpDebugVariables(scpi_t *context) {
    char buffer[100];

    snprintf(buffer, sizeof(buffer), "CH%d U_DAC = %d", powerChannelIndex + 1, (int)sync.m_uLastValue);
    SCPI_ResultText(context, buffer);

    snprintf(buffer, sizeof(buffer), "CH%d U_MON = %d", powerChannelIndex + 1, (int)u.mon_adc);
    SCPI_ResultText(context, buffer);

    snprintf(buffer, sizeof(buffer), "CH%d U_MON_DAC = %.4f", powerChannelIndex + 1, m_uLastMonDac);
    SCPI_ResultText(context, buffer);

    snprintf(buffer, sizeof(buffer), "CH%d I_DAC = %d", powerChannelIndex + 1, (int)sync.m_iLastValue);
    SCPI_ResultText(context, buffer);

    snprintf(buffer, sizeof(buffer), "CH%d I_MON = %d", powerChannelIndex + 1, (int)i.mon_adc);
    SCPI_ResultText(context, buffer);

    snprintf(buffer, sizeof(buffer), "CH%d I_MON_DAC = %.4f", powerChannelIndex + 1, m_iLastMonDac);
    SCPI_ResultText(context, buffer);
}

////////////////////////////////////////////////////////////////////////////////
// Module owned channel

static const char *g_moduleFieldNames[GenericPowerChannel::MF_COUNT] = {
    "ch_u_set",
    "ch_i_set",
    "ch_u_step",
    "ch_i_step",
    "ch_u_limit",
    "ch_i_limit",
    "ch_p_limit",
    "ch_ovp_state",
    "ch_ovp_type",
    "ch_ovp_level",
    "ch_ovp_delay",
    "ch_ocp_state",
    "ch_ocp_delay",
    "ch_opp_state",
    "ch_opp_level",
    "ch_opp_delay",
    "ch_output_enable",
    "ch_rsense",
    "ch_rprog",
    "ch_current_range_selection",
    "ch_auto_range",
    "ch_cal_enabled",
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
    "ch_i_func_duty",
    "ch_clear_protection"
};

// waveform parameter of the function generator resource for the module field
static float *getWaveformParameter(function_generator::WaveformParameters *waveformParameters, int field) {
    switch ((field - GenericPowerChannel::MF_U_FUNC_WAVEFORM) % 6) {
    case 1: return &waveformParameters->frequency;
    case 2: return &waveformParameters->phaseShift;
    case 3: return &waveformParameters->amplitude;
    case 4: return &waveformParameters->offset;
    case 5: return &waveformParameters->dutyCycle;
    }
    return nullptr;
}

static bool isFuncField(int field) {
    return field >= GenericPowerChannel::MF_U_FUNC_WAVEFORM && field <= GenericPowerChannel::MF_I_FUNC_DUTY;
}

static int getFuncFieldResourceIndex(int field) {
    return field >= GenericPowerChannel::MF_I_FUNC_WAVEFORM ? 1 : 0;
}

// time after a setting is sent to the module, during which the old value,
// still sent by the module, is ignored
#define MODULE_FIELD_PENDING_MS 200

bool GenericPowerChannel::isModuleOwned() {
    if (!moduleOwnedChecked) {
        GenericModule *module = (GenericModule *)g_slots[channelAddress.slotIndex];
        if (module->findDibField(g_moduleFieldNames[MF_U_SET]) == -1) {
            // not a module owned channel or no assets yet
            return false;
        }

        moduleOwned = true;
        for (int field = 0; field < MF_COUNT; field++) {
            moduleFieldIndex[field] = module->findDibField(g_moduleFieldNames[field]);
            if (moduleFieldIndex[field] == -1) {
                printf("CH%d module field %s not found\n", powerChannelIndex + 1, g_moduleFieldNames[field]);
                moduleOwned = false;
            }
            // the first time BB3+ settings (e.g. from the profile) are sent
            // to the module
            moduleFieldLast[field] = NAN;
            moduleFieldPendingUntil[field] = 0;
        }
        moduleOwnedChecked = true;
    }
    return moduleOwned;
}

float GenericPowerChannel::getModuleFieldLocalValue(int field) {
    switch (field) {
    case MF_U_SET: return u.set;
    case MF_I_SET: return i.set;
    case MF_U_STEP: return u.step;
    case MF_I_STEP: return i.step;
    case MF_U_LIMIT: return u.limit;
    case MF_I_LIMIT: return i.limit;
    case MF_P_LIMIT: return p_limit;
    case MF_OVP_STATE: return (float)prot_conf.flags.u_state;
    case MF_OVP_TYPE: return (float)prot_conf.flags.u_type;
    case MF_OVP_LEVEL: return prot_conf.u_level;
    case MF_OVP_DELAY: return prot_conf.u_delay;
    case MF_OCP_STATE: return (float)prot_conf.flags.i_state;
    case MF_OCP_DELAY: return prot_conf.i_delay;
    case MF_OPP_STATE: return (float)prot_conf.flags.p_state;
    case MF_OPP_LEVEL: return prot_conf.p_level;
    case MF_OPP_DELAY: return prot_conf.p_delay;
    case MF_OUTPUT_ENABLE: return (float)flags.outputEnabled;
    case MF_RSENSE: return (float)flags.senseEnabled;
    case MF_RPROG: return (float)flags.rprogEnabled;
    case MF_CURRENT_RANGE_SELECTION: return (float)flags.currentRangeSelectionMode;
    case MF_AUTO_RANGE: return (float)flags.autoSelectCurrentRange;
    case MF_CAL_ENABLED: return (float)flags.calEnabled;
    case MF_U_TRIGGER_MODE: return (float)moduleTriggerMode[0];
    case MF_I_TRIGGER_MODE: return (float)moduleTriggerMode[1];
    case MF_U_TRIGGER_LEVEL: return u.triggerLevel;
    case MF_I_TRIGGER_LEVEL: return i.triggerLevel;
    case MF_U_RAMP_DURATION: return u.rampDuration;
    case MF_I_RAMP_DURATION: return i.rampDuration;
    case MF_OUTPUT_DELAY: return outputDelayDuration;
    case MF_TRIGGER_OUTPUT_STATE: return (float)flags.triggerOutputState;
    case MF_TRIGGER_ON_LIST_STOP: return (float)flags.triggerOnListStop;
    }

    if (isFuncField(field)) {
        auto waveformParameters = function_generator::getWaveformParameters(channelAddress, getFuncFieldResourceIndex(field));
        if (!waveformParameters) {
            // not in the function generator: the module value is kept
            return moduleFieldLast[field];
        }
        float *parameter = getWaveformParameter(waveformParameters, field);
        return parameter ? *parameter : (float)waveformParameters->waveform;
    }

    return 0;
}

void GenericPowerChannel::setModuleTriggerMode(int resourceIndex, TriggerMode mode) {
    if (moduleTriggerMode[resourceIndex] != mode) {
        moduleTriggerMode[resourceIndex] = mode;
        function_generator::onTriggerModeChanged(channelAddress, resourceIndex, mode, nullptr);
    }
}

void GenericPowerChannel::loadFunctionGeneratorParameters(int resourceIndex) {
    GenericModule *module = (GenericModule *)g_slots[channelAddress.slotIndex];
    int firstField = resourceIndex == 0 ? MF_U_FUNC_WAVEFORM : MF_I_FUNC_WAVEFORM;
    for (int field = firstField; field < firstField + 6; field++) {
        float value = module->getDibField(moduleFieldIndex[field]).toFloat();
        setModuleFieldLocalValue(field, value);
        moduleFieldLast[field] = value;
        moduleFieldPendingUntil[field] = 0;
    }
}

void GenericPowerChannel::setModuleFieldLocalValue(int field, float value) {
    unsigned flag = value != 0 ? 1 : 0;
    switch (field) {
    case MF_U_SET: u.set = value; break;
    case MF_I_SET: i.set = value; break;
    case MF_U_STEP: u.step = value; break;
    case MF_I_STEP: i.step = value; break;
    case MF_U_LIMIT: u.limit = value; break;
    case MF_I_LIMIT: i.limit = value; break;
    case MF_P_LIMIT: p_limit = value; break;
    case MF_OVP_STATE: prot_conf.flags.u_state = flag; break;
    case MF_OVP_TYPE: prot_conf.flags.u_type = flag; break;
    case MF_OVP_LEVEL: prot_conf.u_level = value; break;
    case MF_OVP_DELAY: prot_conf.u_delay = value; break;
    case MF_OCP_STATE: prot_conf.flags.i_state = flag; break;
    case MF_OCP_DELAY: prot_conf.i_delay = value; break;
    case MF_OPP_STATE: prot_conf.flags.p_state = flag; break;
    case MF_OPP_LEVEL: prot_conf.p_level = value; break;
    case MF_OPP_DELAY: prot_conf.p_delay = value; break;
    case MF_OUTPUT_ENABLE:
        if (flag != flags.outputEnabled) {
            // e.g. the module disabled the output because of a protection
            flags.outputEnabled = flag;
            executeOutputEnable(flag != 0);
        }
        break;
    case MF_RSENSE:
        flags.senseEnabled = flag;
        setOperBits(OPER_ISUM_RSENS_ON, flag != 0);
        break;
    case MF_RPROG:
        flags.rprogEnabled = flag;
        setOperBits(OPER_ISUM_RPROG_ON, flag != 0);
        break;
    case MF_CURRENT_RANGE_SELECTION: flags.currentRangeSelectionMode = (unsigned)value; break;
    case MF_AUTO_RANGE: flags.autoSelectCurrentRange = flag; break;
    case MF_CAL_ENABLED: flags.calEnabled = flag; break;
    case MF_U_TRIGGER_MODE:
    case MF_I_TRIGGER_MODE:
        {
            int resourceIndex = field == MF_U_TRIGGER_MODE ? 0 : 1;
            if (moduleTriggerMode[resourceIndex] != (TriggerMode)(int)value) {
                moduleTriggerMode[resourceIndex] = (TriggerMode)(int)value;
                // e.g. changed with SCPI or in the module pages: the resource
                // is added to or removed from the function generator
                function_generator::onTriggerModeChanged(channelAddress, resourceIndex, moduleTriggerMode[resourceIndex], nullptr);
            }
        }
        break;
    case MF_U_TRIGGER_LEVEL: u.triggerLevel = value; break;
    case MF_I_TRIGGER_LEVEL: i.triggerLevel = value; break;
    case MF_U_RAMP_DURATION: u.rampDuration = value; break;
    case MF_I_RAMP_DURATION: i.rampDuration = value; break;
    case MF_OUTPUT_DELAY: outputDelayDuration = value; break;
    case MF_TRIGGER_OUTPUT_STATE: flags.triggerOutputState = flag; break;
    case MF_TRIGGER_ON_LIST_STOP: flags.triggerOnListStop = (unsigned)value; break;
    default:
        if (isFuncField(field)) {
            auto waveformParameters = function_generator::getWaveformParameters(channelAddress, getFuncFieldResourceIndex(field));
            if (waveformParameters) {
                float *parameter = getWaveformParameter(waveformParameters, field);
                if (parameter) {
                    *parameter = value;
                } else {
                    waveformParameters->waveform = (function_generator::Waveform)(int)value;
                }
            }
        }
        break;
    }
}

void GenericPowerChannel::moduleOwnedTick() {
    if (!moduleStateReceived) {
        return;
    }

    if (!(moduleState.flags & BB3P_POWER_STATE_POWER_OK)) {
        DebugTrace("Ch%d power not OK\n", powerChannelIndex + 1);
        generateChannelError(SCPI_ERROR_CH1_FAULT_DETECTED, powerChannelIndex);
        powerDownOnlyPowerChannels();
        return;
    }

    GenericModule *module = (GenericModule *)g_slots[channelAddress.slotIndex];
    uint32_t now = millis();

    // function generator resources added (e.g. trigger mode changed): the
    // waveform parameters of the module
    for (int resourceIndex = 0; resourceIndex < 2; resourceIndex++) {
        bool present = function_generator::getWaveformParameters(channelAddress, resourceIndex) != nullptr;
        if (present && !funcResourcePresent[resourceIndex]) {
            loadFunctionGeneratorParameters(resourceIndex);
        }
        funcResourcePresent[resourceIndex] = present;
    }

    // settings
    for (int field = 0; field < MF_CLEAR_PROTECTION; field++) {
        // changed by the module
        float moduleValue = module->getDibField(moduleFieldIndex[field]).toFloat();
        if (moduleValue == moduleFieldLast[field]) {
            moduleFieldPendingUntil[field] = 0;
        } else if (!isNaN(moduleFieldLast[field])) {
            if (moduleFieldPendingUntil[field] != 0 && (int32_t)(moduleFieldPendingUntil[field] - now) > 0) {
                // the old value, the module didn't receive the new one yet
            } else {
                moduleFieldPendingUntil[field] = 0;
                moduleFieldLast[field] = moduleValue;
                setModuleFieldLocalValue(field, moduleValue);
            }
        }

        // changed by BB3+
        float localValue = getModuleFieldLocalValue(field);
        if (isNaN(localValue)) {
            continue;
        }
        if (localValue != moduleFieldLast[field]) {
            moduleFieldLast[field] = localValue;
            moduleFieldPendingUntil[field] = now + MODULE_FIELD_PENDING_MS;
            module->setDibField(moduleFieldIndex[field], eez::Value(localValue, VALUE_TYPE_FLOAT));
        }
    }

    // measured values
    u.mon_last = moduleState.u_mon_last;
    u.mon = moduleState.u_mon;
    u.mon_measured = true;
    i.mon_last = moduleState.i_mon_last;
    i.mon = moduleState.i_mon;
    i.mon_measured = true;

    flags.currentCurrentRange = (moduleState.flags & BB3P_POWER_STATE_CURRENT_RANGE_LOW) ? CURRENT_RANGE_LOW : CURRENT_RANGE_HIGH;

    // calibration (the points are in the module)
    cal_conf.u.numPoints = (moduleState.flags & BB3P_POWER_STATE_U_CAL_EXISTS) ? 2 : 0;
    cal_conf.i[0].numPoints = (moduleState.flags & BB3P_POWER_STATE_I_CAL_EXISTS) ? 2 : 0;
    cal_conf.i[1].numPoints = (moduleState.flags & BB3P_POWER_STATE_I_LOW_CAL_EXISTS) ? 2 : 0;

    // protections
    uint8_t localTripped =
        (ovp.flags.tripped ? 1 : 0) |
        (ocp.flags.tripped ? 2 : 0) |
        (opp.flags.tripped ? 4 : 0);

    if (moduleTripped & ~localTripped) {
        // cleared by BB3+ (clearProtection)
        module->setDibField(moduleFieldIndex[MF_CLEAR_PROTECTION], eez::Value(1, VALUE_TYPE_INT32));
        clearProtectionPendingUntil = now + MODULE_FIELD_PENDING_MS;
        moduleTripped = localTripped;
    }

    if (clearProtectionPendingUntil == 0 || (int32_t)(clearProtectionPendingUntil - now) <= 0) {
        clearProtectionPendingUntil = 0;

        uint8_t stateTripped =
            ((moduleState.flags & BB3P_POWER_STATE_OVP_TRIPPED) ? 1 : 0) |
            ((moduleState.flags & BB3P_POWER_STATE_OCP_TRIPPED) ? 2 : 0) |
            ((moduleState.flags & BB3P_POWER_STATE_OPP_TRIPPED) ? 4 : 0);

        ProtectionValue *protections[3] = { &ovp, &ocp, &opp };
        for (int p = 0; p < 3; p++) {
            protections[p]->flags.tripped = (stateTripped & (1 << p)) ? 1 : 0;
        }

        moduleTripped = stateTripped;
    }

    // status registers (D10): the QUES and OPER INSTrument summary bits of
    // the module
    uint16_t changed = moduleQuesBits ^ moduleState.ques_bits;
    for (int bit = 0; bit < 16; bit++) {
        if (changed & (1 << bit)) {
            setQuesBits(1 << bit, (moduleState.ques_bits & (1 << bit)) != 0);
        }
    }
    moduleQuesBits = moduleState.ques_bits;

    changed = moduleOperBits ^ moduleState.oper_bits;
    for (int bit = 0; bit < 16; bit++) {
        if (changed & (1 << bit)) {
            setOperBits(1 << bit, (moduleState.oper_bits & (1 << bit)) != 0);
        }
    }
    moduleOperBits = moduleState.oper_bits;

    // events (D11)
    while (moduleEventsRead != moduleEventsWrite) {
        uint16_t event = moduleEvents[moduleEventsRead % MODULE_EVENTS_SIZE];
        moduleEventsRead++;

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

// max points in one BB3P_FIELD_TAG_POWER_LIST_POINTS field, it must fit in
// the frame (256 bytes in the simulator)
#define LIST_POINTS_PER_FIELD 8

// Sends the requested steps of the lists (kept on BB3+, see list_program.cpp)
// to the module, as in BB3 list::tick and setListValue.
void GenericPowerChannel::sendListPoints() {
    uint16_t voltageListLength, currentListLength, dwellListLength;
    float *voltageList = channel_dispatcher::getVoltageList(channelAddress, &voltageListLength);
    float *currentList = channel_dispatcher::getCurrentList(channelAddress, &currentListLength);
    float *dwellList = channel_dispatcher::getDwellList(channelAddress, &dwellListLength);
    if (voltageListLength == 0 || currentListLength == 0 || dwellListLength == 0) {
        return;
    }

    uint32_t numSteps = MAX(MAX(voltageListLength, currentListLength), dwellListLength);
    uint16_t count = channel_dispatcher::getListCount(channelAddress);

    float maxCurrent = 0;
    for (uint16_t j = 0; j < currentListLength; j++) {
        if (j == 0 || currentList[j] > maxCurrent) {
            maxCurrent = currentList[j];
        }
    }

    auto getStep = [&](uint32_t step, float &u, float &i, float &dwell) {
        uint32_t it = step % numSteps;
        u = channel_dispatcher::roundChannelValue(channelAddress, UNIT_VOLT, voltageList[it % voltageListLength]);
        i = channel_dispatcher::roundChannelValue(channelAddress, UNIT_AMPER, currentList[it % currentListLength]);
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

    GenericModule *module = (GenericModule *)g_slots[channelAddress.slotIndex];
    module->sendChannelField(channelAddress.subchannelIndex, BB3P_FIELD_TAG_POWER_LIST_POINTS, data, (uint32_t)(p - data));
}

bool GenericPowerChannel::isSignificantInputVoltageDetectedWhenChannellIsOff() {
    return u.mon > SIGNIFICANT_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF;
}

bool GenericPowerChannel::isErrorInputVoltageDetectedWhenChannellIsOff() {
    if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        auto otherPowerChannelIndex = powerChannelIndex == 0 ? 1 : 0;
        auto &otherPowerChannel = PowerChannel::get(otherPowerChannelIndex);
        return u.mon + otherPowerChannel.u.mon > ERROR_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF;
    }
    return u.mon > ERROR_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF;
}    

////////////////////////////////////////////////////////////////////////////////

} // namespace dib_generic
} // namespace eez