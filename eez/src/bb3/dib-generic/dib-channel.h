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
	int getAdvancedOptionsPageId() override;
	void dumpDebugVariables(scpi_t *context) override;
    bool isSignificantInputVoltageDetectedWhenChannellIsOff() override;
    bool isErrorInputVoltageDetectedWhenChannellIsOff() override;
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