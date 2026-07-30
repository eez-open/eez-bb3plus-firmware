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
#include <bb3/psu/psu.h>
#include <bb3/psu/channel.h>
#include <bb3/function_generator.h>

#include "dib-metadata.h"

namespace eez {

using namespace psu;

namespace dib_generic {

struct GenericModule;
struct GenericPowerChannel;

struct PowerChannelSync {
    // BB3P_POWER_FLAG_INPUT_PWRGOOD
    bool m_PWRGOOD;
    // BB3P_POWER_FLAG_INPUT_RSENSE_ERR
    bool m_RPOL;
    // BB3P_POWER_FLAG_INPUT_CC_ACTIVE
    bool m_CC_ACTIVE;
    // BB3P_POWER_FLAG_INPUT_CV_ACTIVE
    bool m_CV_ACTIVE;
    
    int32_t m_uMon;
    int32_t m_iMon;
    int32_t m_uMonDac;
    int32_t m_iMonDac;

    uint32_t m_uSetDac;
    uint32_t m_iSetDac;

    uint32_t m_uLastValue;
    uint32_t m_iLastValue;

    PowerChannelSync(GenericPowerChannel &powerChannel);

    void init();

    void setOutputFlags(uint8_t outputFlags);

    bool isVoltageRampActive();
    bool isVoltageWaveformActive();
    void setVoltage(float volt);
    void setDacVoltage(uint32_t volt_dac);
    void setVoltageRamp(float delay, float duration, float triggerLevel);
    void setVoltageWaveform(function_generator::Waveform waveform, float frequency, float phaseShift, float amplitude, float offset, float dutyCycle);

	bool isCurrentRampActive();
    bool isCurrentWaveformActive();
    void setCurrent(float curr);
    void setDacCurrent(uint32_t curr_dac);
    void setCurrentRamp(float delay, float duration, float triggerLevel);
    void setCurrentWaveform(function_generator::Waveform waveform, float frequency, float phaseShift, float amplitude, float offset, float dutyCycle);

private:
    GenericPowerChannel &channel;

    uint8_t m_outputFlags;
    BB3P_OutputValue m_uOutputValue;
    BB3P_OutputValue m_iOutputValue;

    void setFixedOutputValue(uint16_t tag, BB3P_OutputValue &outputValue, uint32_t value_dac);
    void setRampOutputValue(uint16_t tag, BB3P_OutputValue &outputValue, float delay, float duration, uint32_t value_dac);
    void setWaveformOutputValue(uint16_t tag, BB3P_OutputValue &outputValue, eez::function_generator::Waveform waveform, float frequency, float phaseShift, uint32_t amplitude_dac, uint32_t offset_dac, float dutyCycle);
    void sendField(uint16_t tag, const void *value, uint32_t valueLength);
};

struct GenericPowerChannel : public PowerChannel {
	const PowerChannelMetadata *metadata;

	PowerChannelSync sync;

    float uSet = 0;
	float iSet = 0;

	float uBeforeBalancing = NAN;
	float iBeforeBalancing = NAN;

	float U_CAL_POINTS[MAX_CALIBRATION_POINTS];
	float I_CAL_POINTS[MAX_CALIBRATION_POINTS];
	float I_LOW_RANGE_CAL_POINTS[MAX_CALIBRATION_POINTS];

    bool valueBalancing = false;

    float m_uLastMonDac = 0;
    float m_iLastMonDac = 0;

    uint16_t gpio;
	bool testBit(int io_bit) { return (gpio & (1 << io_bit)) ? true : false; }
    void changeBit(int io_bit, bool set) { gpio = set ? (gpio | (1 << io_bit)) : (gpio & ~(1 << io_bit)); }

    GenericPowerChannel(uint8_t slotIndex, uint8_t powerChannelIndex, uint8_t subchannelIndex, const PowerChannelMetadata *metadata_);

    void queueFields() override;

    // value points to the field value, after the channel index
    void onFieldReceived(uint16_t tag, const uint8_t *value, uint32_t valueLength);

    template <typename T>
    bool readFieldValue(const uint8_t *value, uint32_t valueLength, T &result);

	void getParams(uint16_t moduleRevision);

	static unsigned int copyCalPoints(const ListOfFundamentalType<float> &list, float *points);

	void init() override;
	// Per channel part of the module test, returns false on failure.
	bool test() override;
	void tickSpecific();

	unsigned getRPol() override;
	bool isOvpEnabled() override;
    bool isHwOvpEnabled();
	bool isInCcMode() override;
	bool isInCvMode() override;
	void setOutputEnable(bool enable) override;
    void setRemoteSense(bool enable) override;
	void setRemoteProgramming(bool enable) override;
	void setDacVoltage(uint16_t value) override;
	void setDacVoltageFloat(float value) override;
	void setDacCurrent(uint16_t value) override;
	void setDacCurrentFloat(float value) override;
	bool hasHardwareOutputRamp() override;
	void setVoltageRamp(float delay, float duration, float triggerLevel) override;
	void setCurrentRamp(float delay, float duration, float triggerLevel) override;
	bool hasHardwareOutputWaveform() override;
	void updateFunctionGeneratorOutput();
	void doSetCurrentRange() override;
    bool isVoltageBalanced() const;
    bool isCurrentBalanced() const;
    float getUSet() const override;
    float getISet() const override;
    static void voltageBalancing(PowerChannel &channel);
    static void currentBalancing(PowerChannel &channel);
    static void restoreVoltageToValueBeforeBalancing(PowerChannel &channel);
    static void restoreCurrentToValueBeforeBalancing(PowerChannel &channel);
    void getVoltageStepValues(StepValues *stepValues, bool calibrationMode) override;
    void setVoltageEncoderMode(EncoderMode encoderMode) override;
	void getCurrentStepValues(StepValues *stepValues, bool calibrationMode, bool highRange) override;
    void setCurrentEncoderMode(EncoderMode encoderMode) override;
    void getPowerStepValues(StepValues *stepValues) override;
    void setPowerEncoderMode(EncoderMode encoderMode) override;
	bool isPowerLimitExceeded(float u, float i, int *err) override;
	float readTemperature();
	void dumpDebugVariables(scpi_t *context) override;
    bool isSignificantInputVoltageDetectedWhenChannellIsOff() override;
    bool isErrorInputVoltageDetectedWhenChannellIsOff() override;

    ////////////////////////////////////////////////////////////////////////
    // Module owned channel (DCP405+): the module runs the channel and has
    // the SCPI commands, it sends its state in BB3P_FIELD_TAG_POWER_STATE
    // and its settings are custom fields (ch_u_set, ...). Until the BB3+
    // GUI is bound to the module (and PowerChannel is removed), the state
    // is mirrored to PowerChannel and the settings are synchronized both
    // ways: changed by the module (e.g. SCPI) - copied to PowerChannel,
    // changed in PowerChannel (e.g. GUI, profile, *RST) - sent to the
    // module.

    enum ModuleField {
        MF_U_SET,
        MF_I_SET,
        MF_U_STEP,
        MF_I_STEP,
        MF_U_LIMIT,
        MF_I_LIMIT,
        MF_P_LIMIT,
        MF_OVP_STATE,
        MF_OVP_TYPE,
        MF_OVP_LEVEL,
        MF_OVP_DELAY,
        MF_OCP_STATE,
        MF_OCP_DELAY,
        MF_OPP_STATE,
        MF_OPP_LEVEL,
        MF_OPP_DELAY,
        MF_OUTPUT_ENABLE,
        MF_RSENSE,
        MF_RPROG,
        MF_CURRENT_RANGE_SELECTION,
        MF_AUTO_RANGE,
        MF_CAL_ENABLED,
        MF_U_TRIGGER_MODE,
        MF_I_TRIGGER_MODE,
        MF_U_TRIGGER_LEVEL,
        MF_I_TRIGGER_LEVEL,
        MF_U_RAMP_DURATION,
        MF_I_RAMP_DURATION,
        MF_OUTPUT_DELAY,
        MF_TRIGGER_OUTPUT_STATE,
        MF_TRIGGER_ON_LIST_STOP,
        // function generator waveform parameters of the U and I resources:
        // the BB3+ function generator (page, SCPI) edits them, the module
        // executes the waveforms
        MF_U_FUNC_WAVEFORM,
        MF_U_FUNC_FREQUENCY,
        MF_U_FUNC_PHASE_SHIFT,
        MF_U_FUNC_AMPLITUDE,
        MF_U_FUNC_OFFSET,
        MF_U_FUNC_DUTY,
        MF_I_FUNC_WAVEFORM,
        MF_I_FUNC_FREQUENCY,
        MF_I_FUNC_PHASE_SHIFT,
        MF_I_FUNC_AMPLITUDE,
        MF_I_FUNC_OFFSET,
        MF_I_FUNC_DUTY,
        // not synchronized, BB3+ sets it to clear the protections
        MF_CLEAR_PROTECTION,
        MF_COUNT
    };

    // the resource (0 U, 1 I) is in the function generator (it has the
    // waveform parameters), the parameters are loaded from the module when
    // it is added
    bool funcResourcePresent[2] = { false, false };
    void loadFunctionGeneratorParameters(int resourceIndex);

    bool moduleOwnedChecked = false;
    bool moduleOwned = false;
    int moduleFieldIndex[MF_COUNT];
    // value last received from or sent to the module
    float moduleFieldLast[MF_COUNT];
    // sent to the module, its old value can still be received until then
    uint32_t moduleFieldPendingUntil[MF_COUNT];

    BB3P_PowerState moduleState;
    bool moduleStateReceived = false;

    uint32_t moduleChannelIndexSentMs = 0;

    // tripped protections (bit 0 - OVP, 1 - OCP, 2 - OPP) applied from the
    // module
    uint8_t moduleTripped = 0;
    uint32_t clearProtectionPendingUntil = 0;

    // trigger modes of the module (U, I), not in flags.voltageTriggerMode and
    // flags.currentTriggerMode, so the BB3+ trigger, list and function
    // generator code doesn't run the channel
    TriggerMode moduleTriggerMode[2] = { TRIGGER_MODE_FIXED, TRIGGER_MODE_FIXED };
    // trigger mode changed by BB3+ (e.g. the ramp and delay page), sent to the
    // module
    void setModuleTriggerMode(int resourceIndex, TriggerMode mode);

    // BB3P_FIELD_TAG_POWER_EVENT received (comm thread), handled in
    // moduleOwnedTick() (PSU thread)
    static const int MODULE_EVENTS_SIZE = 8;
    uint16_t moduleEvents[MODULE_EVENTS_SIZE];
    std::atomic<uint32_t> moduleEventsWrite{0};
    uint32_t moduleEventsRead = 0;

    // QUES and OPER bits of the module applied to the BB3+ registers
    uint16_t moduleQuesBits = 0;
    uint16_t moduleOperBits = 0;

    // BB3P_FIELD_TAG_POWER_LIST_REQUEST, answered in queueFields()
    std::atomic<bool> listRequestPending{false};
    std::atomic<uint32_t> listRequestFirstStep{0};
    std::atomic<uint8_t> listRequestNumPoints{0};
    void sendListPoints();

    bool isModuleOwned() override;
    void moduleOwnedTick();
    float getModuleFieldLocalValue(int field);
    void setModuleFieldLocalValue(int field, float value);
};

////////////////////////////////////////////////////////////////////////////////

struct DigitalInputChannel : public DibChannel {
    DigitalInputChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_DIGITAL_INPUT, slotIndex, subchannelIndex) {}
    
    void init() override {}
    void queueFields() override {}
};

struct DigitalOutputChannel : public DibChannel {
    DigitalOutputChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_DIGITAL_OUTPUT, slotIndex, subchannelIndex) {}

    void init() override {}
    void queueFields() override {}
};

struct AnalogInputChannel : public DibChannel {
    AnalogInputChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_ANALOG_INPUT, slotIndex, subchannelIndex) {}

    void init() override {}
    void queueFields() override {}
};

struct AnalogOutputChannel : public DibChannel {
    AnalogOutputChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_ANALOG_OUTPUT, slotIndex, subchannelIndex) {}

    void init() override {}
    void queueFields() override {}
};

struct PWMSourceChannel : public DibChannel {
    PWMSourceChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_PWM_SOURCE, slotIndex, subchannelIndex) {}
    
    void init() override {}
    void queueFields() override {}
};

struct RelayChannel : public DibChannel {
    RelayChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_RELAY, slotIndex, subchannelIndex) {}

    void init() override {}
    void queueFields() override {}
};

struct RouteChannel : public DibChannel {
    RouteChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_ROUTE, slotIndex, subchannelIndex) {}

    void init() override {}
    void queueFields() override {}
};

struct TemperatureChannel : public DibChannel {
    TemperatureChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_TEMPERATURE, slotIndex, subchannelIndex) {}

    void init() override {}
    void queueFields() override {}
};

struct UserChannel : public DibChannel {
    UserChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_USER, slotIndex, subchannelIndex) {}

    void init() override {}
    void queueFields() override {}
};

struct UnknownChannel : public DibChannel {
    UnknownChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_USER, slotIndex, subchannelIndex) {}

    void init() override {}
    void queueFields() override {}
};

} // namespace dib_generic
} // namespace eez