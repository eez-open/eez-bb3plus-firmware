/*
 * EEZ DIB Generic
 * Copyright (C) 2015-present, Envox d.o.o.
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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <eez/conf-internal.h>
#include <eez/flow/flow.h>

#include <bb3/assets.h>
#include <bb3/function_generator.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/profile.h>
#include <bb3/psu/persist_conf.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/calibration.h>
#include <bb3/psu/event_queue.h>
#include <bb3/psu/io_pins.h>
#include <bb3/psu/list_program.h>
#include <bb3/psu/ramp.h>
#include <bb3/psu/temperature.h>
#include <bb3/psu/trigger.h>

#include <bb3/scpi/scpi.h>

#include <bb3/psu/gui/psu.h>
#include <bb3/psu/gui/edit_mode.h>

#include <bb3/gui/document.h>

#include <bb3p-dib-module.h>

#include "dib-generic.h"
#include "dib-bridge.h"
#include "dib-bridge-local.h"
#include "dib-bridge-spi.h"
#include "dib-bridge-usb.h"
#include "dib-metadata.h"

#if defined(EEZ_PLATFORM_STM32)
#include <main.h>
#elif defined(EEZ_PLATFORM_CM5_RASPI)
#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

int dibSyncCnt;

namespace eez {

using namespace psu;

namespace dib_generic {

static const uint32_t MAX_ASSETS_SIZE = 16 * 1024 * 1024;

// how long to wait for the assets field after it was requested
static const uint32_t ASSETS_RESPONSE_TIMEOUT_MS = 1000;

// how long to wait for each following assets frame from the variable frame
// size bridge
static const uint32_t ASSETS_FRAME_TIMEOUT_MS = 1000;

// field header: uint16_t tag followed by uint32_t length
static const int FIELD_HEADER_SIZE = sizeof(uint16_t) + sizeof(uint32_t);

// how long to wait for DIB_SYNC_ACK from all the modules before DIB SYNC pulse
static const uint32_t DIB_SYNC_ACK_TIMEOUT_MS = 100;

////////////////////////////////////////////////////////////////////////////////

enum {
    IO_BIT_OUT_OUTPUT_ENABLE,
    IO_BIT_OUT_REMOTE_SENSE,
    IO_BIT_OUT_REMOTE_PROGRAMMING,
    IO_BIT_OUT_CURRENT_RANGE_50MA,
    IO_BIT_OUT_CURRENT_RANGE_5A,
    IO_BIT_OUT_OVP_ENABLE,
    IO_BIT_OUT_OE_UNCOUPLED_LED,
    IO_BIT_OUT_OE_COUPLED_LED
};

#define CURRENT_WHEN_CHANNEL_IS_OFF 0.002f
#define SIGNIFICANT_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF 0.1f
#define ERROR_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF 40.0f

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

    uint32_t m_uLastValue;
    uint32_t m_iLastValue;

    PowerChannelSync(PowerChannel &powerChannel) : channel(powerChannel) {
    }

    void init() {
        m_outputFlags = 0;
        m_PWRGOOD = true;

        // same as the module state after reset, so nothing needs to be sent
        memset(&m_uOutputValue, 0, sizeof(m_uOutputValue));
        m_uOutputValue.mode = BB3P_OUTPUT_VALUE_MODE_FIXED;
        memset(&m_iOutputValue, 0, sizeof(m_iOutputValue));
        m_iOutputValue.mode = BB3P_OUTPUT_VALUE_MODE_FIXED;
    }

    void setOutputEnable(bool outputEnable) {
        uint8_t outputFlags = outputEnable ? m_outputFlags | BB3P_POWER_FLAG_OUTPUT_OE : m_outputFlags & ~BB3P_POWER_FLAG_OUTPUT_OE;
        if (outputFlags != m_outputFlags) {
            m_outputFlags = outputFlags;
            printf("%d: out %d\n", dibSyncCnt, (int)m_outputFlags);
            sendField(BB3P_FIELD_TAG_POWER_FLAGS_OUTPUT, &m_outputFlags, sizeof(m_outputFlags));
        }
    }

    bool isVoltageRampActive() { return m_uOutputValue.mode == BB3P_OUTPUT_VALUE_MODE_RAMP; }
    bool isVoltageWaveformActive() { return m_uOutputValue.mode == BB3P_OUTPUT_VALUE_MODE_WAVEFORM; };
    void setVoltage(float volt) {
        uint32_t voltDac = (uint32_t)eez::remap(volt, channel.params.U_MIN, (float)channel.params.DAC_MIN, channel.params.U_MAX, (float)channel.params.DAC_MAX);
    	setOutputEnable(channel.isOutputEnabled());
        setDacVoltage(voltDac);
    }
    void setDacVoltage(uint32_t volt_dac) {
        printf("%d: volt %d\n", dibSyncCnt, (int)volt_dac);
        setFixedOutputValue(BB3P_FIELD_TAG_POWER_U_OUTPUT, m_uOutputValue, volt_dac);
    }
    void setVoltageRamp(float delay, float duration, float triggerLevel) {
        uint32_t voltDac = (uint32_t)(uint32_t)eez::remap(triggerLevel, channel.params.U_MIN, (float)channel.params.DAC_MIN, channel.params.U_MAX, (float)channel.params.DAC_MAX);
        setRampOutputValue(BB3P_FIELD_TAG_POWER_U_OUTPUT, m_uOutputValue, delay, duration, voltDac);
    }
    void setVoltageWaveform(eez::function_generator::Waveform waveform, float frequency, float phaseShift, float amplitude, float offset, float dutyCycle) {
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

    bool isCurrentRampActive() { return m_iOutputValue.mode == BB3P_OUTPUT_VALUE_MODE_RAMP; }
    bool isCurrentWaveformActive() { return m_iOutputValue.mode == BB3P_OUTPUT_VALUE_MODE_WAVEFORM; };
    void setCurrent(float curr) {
        uint32_t currDac = (uint32_t)eez::remap(curr, channel.params.I_MIN, (float)channel.params.DAC_MIN, channel.getDualRangeMax(), (float)channel.params.DAC_MAX);
        setDacCurrent(currDac);
    }
    void setDacCurrent(uint32_t curr_dac) {
        printf("%d: curr %d\n", dibSyncCnt, (int)curr_dac);
        setOutputEnable(channel.isOutputEnabled());
        setFixedOutputValue(BB3P_FIELD_TAG_POWER_I_OUTPUT, m_iOutputValue, curr_dac);
    }
    void setCurrentRamp(float delay, float duration, float triggerLevel) {
        uint32_t currDac = (uint32_t)eez::remap(triggerLevel, channel.params.I_MIN, (float)channel.params.DAC_MIN, channel.getDualRangeMax(), (float)channel.params.DAC_MAX);
        setRampOutputValue(BB3P_FIELD_TAG_POWER_I_OUTPUT, m_iOutputValue, delay, duration, currDac);
    }
    void setCurrentWaveform(eez::function_generator::Waveform waveform, float frequency, float phaseShift, float amplitude, float offset, float dutyCycle) {
        // See the comment in setVoltageWaveform: DC's absolute level travels as
        // the offset (with amplitude 0), matching how the formula is evaluated.
        bool isDc = waveform == eez::function_generator::WAVEFORM_DC;
        float effectiveAmplitude = isDc ? 0.0f : amplitude;
        float effectiveOffset = isDc ? amplitude : offset;

        uint32_t amplitudeDac = (uint32_t)(effectiveAmplitude * ((float)channel.params.DAC_MAX - (float)channel.params.DAC_MIN) / (channel.getDualRangeMax() - channel.params.I_MIN));
        uint32_t offsetDac = (uint32_t)eez::remap(effectiveOffset, channel.params.I_MIN, (float)channel.params.DAC_MIN, channel.getDualRangeMax(), (float)channel.params.DAC_MAX);

        setWaveformOutputValue(BB3P_FIELD_TAG_POWER_I_OUTPUT, m_iOutputValue, waveform, frequency, phaseShift, amplitudeDac, offsetDac, dutyCycle);
    }

private:
    PowerChannel &channel;

    uint8_t m_outputFlags;
    BB3P_OutputValue m_uOutputValue;
    BB3P_OutputValue m_iOutputValue;

    void setFixedOutputValue(uint16_t tag, BB3P_OutputValue &outputValue, uint32_t value_dac) {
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

    void setRampOutputValue(uint16_t tag, BB3P_OutputValue &outputValue, float delay, float duration, uint32_t value_dac) {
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

    void setWaveformOutputValue(uint16_t tag, BB3P_OutputValue &outputValue, eez::function_generator::Waveform waveform, float frequency, float phaseShift, uint32_t amplitude_dac, uint32_t offset_dac, float dutyCycle) {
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

    // Defined after GenericModule.
    void sendField(uint16_t tag, const void *value, uint32_t valueLength);
};

struct GenericModule;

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

    int16_t m_uLastMonDac;
    int16_t m_iLastMonDac;

    uint16_t gpio;
	bool testBit(int io_bit) { return (gpio & (1 << io_bit)) ? true : false; }
    void changeBit(int io_bit, bool set) { gpio = set ? (gpio | (1 << io_bit)) : (gpio & ~(1 << io_bit)); }

    GenericPowerChannel(uint8_t slotIndex, uint8_t powerChannelIndex, uint8_t subchannelIndex, const PowerChannelMetadata *metadata_)
        : PowerChannel(slotIndex, powerChannelIndex, subchannelIndex), metadata(metadata_), sync(*this)
    {
		sync.init();

		channelHistory = new ChannelHistory(*this);
	}

    // value points to the field value, after the channel index
    void onFieldReceived(uint16_t tag, const uint8_t *value, uint32_t valueLength) {
        if (tag == BB3P_FIELD_TAG_POWER_FLAGS_INPUT) {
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
        }
    }

    template <typename T>
    bool readFieldValue(const uint8_t *value, uint32_t valueLength, T &result) {
        if (valueLength != sizeof(T)) {
            printf("CH%d invalid DIB module field length: %u\n", powerChannelIndex + 1, (unsigned)valueLength);
            return false;
        }
        memcpy(&result, value, sizeof(T));
        return true;
    }

	void getParams(uint16_t moduleRevision) override {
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

	static unsigned int copyCalPoints(const ListOfFundamentalType<float> &list, float *points) {
		unsigned int numPoints = list.count < MAX_CALIBRATION_POINTS ? list.count : MAX_CALIBRATION_POINTS;
		for (unsigned int i = 0; i < numPoints; i++) {
			points[i] = list[i];
		}
		return numPoints;
	}

	void init() override {
	}

	// Per channel part of the module test, returns false on failure.
	bool test() override {
        if (!channel_dispatcher::isModuleEnabled(channelAddress.slotIndex)) {
            return true;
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

	void tickSpecific() override {
		updateFunctionGeneratorOutput();

		if (!sync.m_PWRGOOD) {
			DebugTrace("Ch%d PWRGOOD bit changed to 0, gpio=%d\n", powerChannelIndex + 1, (int)gpio);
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

	unsigned getRPol() override {
		return sync.m_RPOL;
	}

	bool isOvpEnabled() override {
		return prot_conf.flags.u_state ? true : false;
	}

    bool isHwOvpEnabled() {
	    return isOvpEnabled() && prot_conf.flags.u_type && !flags.rprogEnabled;
    }

	bool isInCcMode() override {
		return sync.m_CC_ACTIVE;
	}

	bool isInCvMode() override {
		return sync.m_CV_ACTIVE;
	}

	void setOutputEnable(bool enable) override {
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

    void setRemoteSense(bool enable) override {
		changeBit(IO_BIT_OUT_REMOTE_SENSE, enable);
	}

	void setRemoteProgramming(bool enable) override {
		changeBit(IO_BIT_OUT_REMOTE_PROGRAMMING, enable);
	}

	void setDacVoltage(uint16_t value) override {
		sync.setDacVoltage(value);
    }

	void setDacVoltageFloat(float value) override {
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

	void setDacCurrent(uint16_t value) override {
		sync.setDacCurrent(value);
	}

	void setDacCurrentFloat(float value) override {
		iSet = value;

        if (testBit(IO_BIT_OUT_OUTPUT_ENABLE)) {
		    sync.setCurrent(value);
        }

        if (!valueBalancing) {
            iBeforeBalancing = NAN;
            restoreVoltageToValueBeforeBalancing(*this);
        }
	}

	bool hasHardwareOutputRamp() override {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
		return true;
#else
		return false;
#endif
	}

	void setVoltageRamp(float delay, float duration, float triggerLevel) override {
		sync.setVoltageRamp(delay, duration, triggerLevel);
	}

	void setCurrentRamp(float delay, float duration, float triggerLevel) override {
		sync.setCurrentRamp(delay, duration, triggerLevel);
	}

	bool hasHardwareOutputWaveform() override {
		return true;
	}

	// Called every tick from tickSpecific(). While the function generator is
	// active for this channel's U or I resource, hand the waveform parameters
	// off to the DCP405+ onboard MCU (OUTPUT_VALUE_MODE_WAVEFORM) instead of
	// computing and setting a new DAC value on every tick. When the function
	// generator stops (or the resource's trigger mode changes away from it),
	// switch back to a fixed value equal to the last commanded set point.
	void updateFunctionGeneratorOutput() {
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

	void doSetCurrentRange() override {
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

    bool isVoltageBalanced() const {
        return !isNaN(uBeforeBalancing);
    }

    bool isCurrentBalanced() const {
        return !isNaN(iBeforeBalancing);
    }

    float getUSet() const override {
        return isVoltageBalanced() ? uBeforeBalancing : u.set;
    }

    float getISet() const override {
        return isCurrentBalanced() ? iBeforeBalancing : i.set;
    }

    static void voltageBalancing(psu::PowerChannel &channel) {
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

    static void currentBalancing(psu::PowerChannel &channel) {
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

    static void restoreVoltageToValueBeforeBalancing(psu::PowerChannel &channel) {
        GenericPowerChannel &powerChannel = (GenericPowerChannel &)channel;
        if (!isNaN(powerChannel.uBeforeBalancing)) {
            // DebugTrace("Restore voltage to value before balancing: %f", uBeforeBalancing);
            channel.setVoltage(powerChannel.uBeforeBalancing);
            powerChannel.uBeforeBalancing = NAN;
        }
    }

    static void restoreCurrentToValueBeforeBalancing(psu::PowerChannel &channel) {
        GenericPowerChannel &powerChannel = (GenericPowerChannel &)channel;
        if (!isNaN(powerChannel.iBeforeBalancing)) {
            // DebugTrace("Restore current to value before balancing: %f", index, iBeforeBalancing);
            channel.setCurrent(powerChannel.iBeforeBalancing);
            powerChannel.iBeforeBalancing = NAN;
        }
    }

    void getVoltageStepValues(StepValues *stepValues, bool calibrationMode) override {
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

    void setVoltageEncoderMode(EncoderMode encoderMode) override {
        psu::gui::edit_mode_step::g_dcpVoltageEncoderMode = encoderMode;
    }
    
	void getCurrentStepValues(StepValues *stepValues, bool calibrationMode, bool highRange) override {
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

    void setCurrentEncoderMode(EncoderMode encoderMode) override {
        psu::gui::edit_mode_step::g_dcpCurrentEncoderMode = encoderMode;
    }

    void getPowerStepValues(StepValues *stepValues) override {
        static float values[] = { 0.01f, 0.1f, 1.0f, 10.0f };
        stepValues->values = values;
        stepValues->count = sizeof(values) / sizeof(float);
		stepValues->unit = UNIT_WATT;

		stepValues->encoderSettings.accelerationEnabled = true;
		stepValues->encoderSettings.range = params.PTOT;
		stepValues->encoderSettings.step = params.P_RESOLUTION;
        stepValues->encoderSettings.mode = psu::gui::edit_mode_step::g_dcpPowerEncoderMode;
	}
	
    void setPowerEncoderMode(EncoderMode encoderMode) override {
        psu::gui::edit_mode_step::g_dcpPowerEncoderMode = encoderMode;
    }

	bool isPowerLimitExceeded(float u, float i, int *err) override {
		if (u * i > channel_dispatcher::getPowerLimit(this->channelAddress)) {
			if (err) {
				*err = SCPI_ERROR_POWER_LIMIT_EXCEEDED;
			}
			return true;
		}
		return false;
	}

	float readTemperature() {
		return 25.0f;
	}

	int getAdvancedOptionsPageId() override {
		return eez::gui::PAGE_ID_CH_SETTINGS_ADV_OPTIONS;
	}

	void dumpDebugVariables(scpi_t *context) override {
		char buffer[100];

		snprintf(buffer, sizeof(buffer), "CH%d U_DAC = %d", powerChannelIndex + 1, (int)sync.m_uLastValue);
		SCPI_ResultText(context, buffer);

		snprintf(buffer, sizeof(buffer), "CH%d U_MON = %d", powerChannelIndex + 1, (int)u.mon_adc);
		SCPI_ResultText(context, buffer);

		snprintf(buffer, sizeof(buffer), "CH%d U_MON_DAC = %d", powerChannelIndex + 1, (int)m_uLastMonDac);
		SCPI_ResultText(context, buffer);

		snprintf(buffer, sizeof(buffer), "CH%d I_DAC = %d", powerChannelIndex + 1, (int)sync.m_iLastValue);
		SCPI_ResultText(context, buffer);

		snprintf(buffer, sizeof(buffer), "CH%d I_MON = %d", powerChannelIndex + 1, (int)i.mon_adc);
		SCPI_ResultText(context, buffer);

		snprintf(buffer, sizeof(buffer), "CH%d I_MON_DAC = %d", powerChannelIndex + 1, (int)m_iLastMonDac);
		SCPI_ResultText(context, buffer);
	}

    bool isSignificantInputVoltageDetectedWhenChannellIsOff() override {
        return u.mon > SIGNIFICANT_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF;
    }

    bool isErrorInputVoltageDetectedWhenChannellIsOff() override {
        if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
            auto otherPowerChannelIndex = powerChannelIndex == 0 ? 1 : 0;
            auto &otherPowerChannel = PowerChannel::get(otherPowerChannelIndex);
            return u.mon + otherPowerChannel.u.mon > ERROR_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF;
        }
        return u.mon > ERROR_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF;
    }    
};

////////////////////////////////////////////////////////////////////////////////

struct DigitalInputChannel : public DibChannel {
    DigitalInputChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_DIGITAL_INPUT, slotIndex, subchannelIndex) {}
    
    void init() override {}
};

struct DigitalOutputChannel : public DibChannel {
    DigitalOutputChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_DIGITAL_OUTPUT, slotIndex, subchannelIndex) {}

    void init() override {}
};

struct AnalogInputChannel : public DibChannel {
    AnalogInputChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_ANALOG_INPUT, slotIndex, subchannelIndex) {}

    void init() override {}
};

struct AnalogOutputChannel : public DibChannel {
    AnalogOutputChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_ANALOG_OUTPUT, slotIndex, subchannelIndex) {}

    void init() override {}
};

struct PWMSourceChannel : public DibChannel {
    PWMSourceChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_PWM_SOURCE, slotIndex, subchannelIndex) {}
    
    void init() override {}
};

struct RelayChannel : public DibChannel {
    RelayChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_RELAY, slotIndex, subchannelIndex) {}

    void init() override {}
};

struct RouteChannel : public DibChannel {
    RouteChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_ROUTE, slotIndex, subchannelIndex) {}

    void init() override {}
};

struct TemperatureChannel : public DibChannel {
    TemperatureChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_TEMPERATURE, slotIndex, subchannelIndex) {}

    void init() override {}
};

struct UserChannel : public DibChannel {
    UserChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_USER, slotIndex, subchannelIndex) {}

    void init() override {}
};

struct UnknownChannel : public DibChannel {
    UnknownChannel(uint8_t slotIndex, uint8_t subchannelIndex)
        : DibChannel(DIB_CHANNEL_TYPE_USER, slotIndex, subchannelIndex) {}

    void init() override {}
};

////////////////////////////////////////////////////////////////////////////////

struct GenericModule : public Module {
    friend Module *createModule(uint16_t moduleType);

    DibBridge *bridge = nullptr;
    void *bridgeContext = nullptr;
    bool transmitFailed = false;

    // sequence number of the last DIB_SYNC sent to the module and if
    // DIB_SYNC_ACK is received for it
    uint32_t dibSyncSeq = 0;
    bool dibSyncAckReceived = true;

    // Received data rate and received U_MON and I_MON pairs rate, shown on the
    // debug page as g_debug_dib1_transfer_rate and g_debug_dib1_adc_sps_rx_rate
    uint32_t rxRateBytes = 0;
    uint32_t rxRateAdcValuePairs = 0;
    uint32_t rxRateStartTime = 0;

    Assets *assets;

    // Fields sent to the module are collected in txFrame and sent in tick().
    uint8_t *txFrame = nullptr;
    uint8_t *rxFrame = nullptr;
    int txFramePos = 0;

    // TODO: free this once we add support to dynamically create/destroy modules
    DibChannel **channels;
    unsigned numChannels;

public:
    GenericModule() {
        moduleType = MODULE_TYPE_GENERIC;
        moduleName = "Generic";
        moduleBrand = "Envox";
        flashMethod = FLASH_METHOD_NONE;
        spiBaudRatePrescaler = 0;
        spiCrcCalculationEnable = false;

        numPowerChannels = 0;
        numOtherChannels = 0;
        isResyncSupported = false;

        testResult = TEST_OK;

        assets = nullptr;

        channels = nullptr;
        numChannels = 0;
    }

    void boot() override {
        // use the first bridge through which the module is available
#if defined(EEZ_PLATFORM_SIMULATOR)
        DibBridge *bridges[] = { &g_dibBridgeLocal };
#elif defined(EEZ_PLATFORM_CM5_RASPI)
        DibBridge *bridges[] = { &g_dibBridgeUSB, &g_dibBridgeSPI, &g_dibBridgeLocal };
#else
        DibBridge *bridges[] = { &g_dibBridgeSPI };
#endif
        for (unsigned i = 0; i < sizeof(bridges) / sizeof(bridges[0]); i++) {
            bridgeContext = bridges[i]->init(slotIndex, moduleType);
            if (bridgeContext) {
                bridge = bridges[i];
                break;
            }
        }

        if (bridge) {
            txFrame = (uint8_t *)calloc(bridge->FRAME_SIZE, 1);
            rxFrame = (uint8_t *)malloc(bridge->FRAME_SIZE);
            if (!txFrame || !rxFrame) {
                printf("Memory allocation failed in DIB module for frame buffers\n");
                ::free(txFrame);
                ::free(rxFrame);
                txFrame = nullptr;
                rxFrame = nullptr;
            } else {
                assets = readAssets();
            }
        }

        if (assets) {
            Metadata *metadata = (Metadata *)(void *)assets->metadata;

            printf("Version: %04x\n", (int)metadata->version);
            printf("Module type: %04x\n", (int)metadata->moduleType);
            printf("Module revision: %04x\n", (int)metadata->moduleRevision);
            printf("Firmware version: %04x\n", (int)metadata->firmwareVersion);
            printf("Module name: %s\n", (const char *)metadata->moduleName);
            printf("Module brand: %s\n", (const char *)metadata->moduleBrand);

            moduleName = (const char *)metadata->moduleName;
            moduleBrand = (const char *)metadata->moduleBrand;

            numChannels = metadata->channels.count;

            channels = (DibChannel **)alloc(numChannels * sizeof(DibChannel *), 0x12acde1f);

            for (uint32_t i = 0; i < numChannels; i++) {
                DibChannelMetadata *channelMetadata = metadata->channels[i];

                int subchannelIndex = i;
                
                printChannelMetadata(channelMetadata, subchannelIndex);

                DibChannel *channel;

                if (channelMetadata->type == DIB_CHANNEL_TYPE_POWER) {
                    numPowerChannels++;

                    void *buffer = malloc(sizeof(GenericPowerChannel));
                    memset(buffer, 0, sizeof(GenericPowerChannel));
                    GenericPowerChannel *powerChannel = new (buffer) GenericPowerChannel(slotIndex, CH_NUM, subchannelIndex, (const PowerChannelMetadata *)channelMetadata);

                    PowerChannel::g_channelAddress[CH_NUM] = ChannelAddress{slotIndex, subchannelIndex};
                    PowerChannel::g_channels[CH_NUM] = powerChannel;
                    powerChannel->initParams(moduleRevision);
                    CH_NUM++;

                    channel = powerChannel;
                } else if (channelMetadata->type == DIB_CHANNEL_TYPE_DIGITAL_INPUT) {
                    channel = new DigitalInputChannel(slotIndex, subchannelIndex);
                } else if (channelMetadata->type == DIB_CHANNEL_TYPE_DIGITAL_OUTPUT) {
                    channel = new DigitalOutputChannel(slotIndex, subchannelIndex);
                } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ANALOG_INPUT) {
                    channel = new AnalogInputChannel(slotIndex, subchannelIndex);
                } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ANALOG_OUTPUT) {
                    channel = new AnalogOutputChannel(slotIndex, subchannelIndex);
                } else if (channelMetadata->type == DIB_CHANNEL_TYPE_PWM_SOURCE) {
                    channel = new PWMSourceChannel(slotIndex, subchannelIndex);
                } else if (channelMetadata->type == DIB_CHANNEL_TYPE_RELAY) {
                    channel = new RelayChannel(slotIndex, subchannelIndex);
                } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ROUTE) {
                    channel = new RouteChannel(slotIndex, subchannelIndex);
                } else if (channelMetadata->type == DIB_CHANNEL_TYPE_TEMPERATURE) {
                    channel = new TemperatureChannel(slotIndex, subchannelIndex);
                } else if (channelMetadata->type == DIB_CHANNEL_TYPE_USER) {
                    channel = new UserChannel(slotIndex, subchannelIndex);
                } else {
                    channel = new UnknownChannel(slotIndex, subchannelIndex);
                }

                channels[i] = channel;
            }

            eez::flow::start(assets);
        }
    }

    DibChannel *findChannel(int subchannelIndex) {
        for (unsigned i = 0; i < numChannels; i++) {
            if (channels[i]->channelAddress.subchannelIndex == subchannelIndex) {
                return channels[i];
            }
        }
        return nullptr;
    }

    bool isPowerChannel(int subchannelIndex) {
        DibChannel *channelInfo = findChannel(subchannelIndex);
        return channelInfo && channelInfo->channelType == DIB_CHANNEL_TYPE_POWER;
    }

    bool isValidSubchannelIndex(int subchannelIndex) override {
        return findChannel(subchannelIndex) != nullptr;
    }

    int getSubchannelIndexFromRelativeChannelIndex(int relativeChannelIndex) override {
        if (relativeChannelIndex >= 0 && relativeChannelIndex < (int)numChannels) {
            return channels[relativeChannelIndex]->channelAddress.subchannelIndex;
        }
        return relativeChannelIndex;
    }

    bool hasOnlyPowerChannels() {
        return numPowerChannels > 0 && numPowerChannels == numChannels;
    }

    void initChannels() override {
		if (!enabled) {
			return;
		}
        if (numPowerChannels > 0) {
            setTestResult(TEST_NONE);
        }
        for (unsigned i = 0; i < numChannels; i++) {
            channels[i]->init();
        }
    }

    void tick() override {
        // exchange a frame every tick, even without queued fields, so the
        // module can send its fields (with variable frame size bridge only
        // received frames are handled if there are no queued fields)
        exchangeFrame();

        updateRxRates();
    }

    // Sends queued fields now, if there are any, instead of waiting for the
    // next tick.
    void flushFrame() {
        if (txFramePos > 0) {
            exchangeFrame();
        }
    }

    // Sends DIB_SYNC, together with all the queued fields, and from now on
    // isDibSyncAckReceived() is false until the module acknowledges it.
    void sendDibSyncField(uint32_t seq) {
        if (!txFrame) {
            return;
        }
        dibSyncSeq = seq;
        dibSyncAckReceived = false;
        // DIB_SYNC must be the last field, exchangeFrame would queue these after it
        queueOutputEnableFields();
        queueField(BB3P_FIELD_TAG_DIB_SYNC, nullptr, &seq, sizeof(seq));
        exchangeFrame();
    }

    bool isDibSyncAckReceived() {
        return dibSyncAckReceived;
    }

    // Handles frames received from the module while waiting for DIB_SYNC_ACK.
    // Fixed frame size bridge has to send a (empty) frame to receive one.
    void receiveFrames(uint32_t timeoutMs) {
        if (!txFrame) {
            return;
        }

        if (!bridge->VARIABLE_FRAME_SIZE) {
            exchangeFrame();
            return;
        }

        int rxFrameLength = bridge->receive(bridgeContext, rxFrame, bridge->FRAME_SIZE, timeoutMs);
        while (rxFrameLength > 0) {
            onFrameReceived(rxFrameLength);
            rxFrameLength = bridge->receive(bridgeContext, rxFrame, bridge->FRAME_SIZE, 0);
        }
        reportTransmitResult(rxFrameLength == 0);
    }

    // Queues channel field (tag, length, channel index, value) for sending to
    // the module. Length covers channel index and value.
    void sendChannelField(int subchannelIndex, uint16_t tag, const void *value, uint32_t valueLength) {
        uint8_t channelIndex = (uint8_t)subchannelIndex;
        queueField(tag, &channelIndex, value, valueLength);
    }

    // Queues field (tag, length, channel index if not nullptr, value) for
    // sending to the module.
    void queueField(uint16_t tag, const uint8_t *channelIndex, const void *value, uint32_t valueLength) {
        if (!txFrame) {
            return;
        }

        uint32_t length = (channelIndex ? sizeof(uint8_t) : 0) + valueLength;
        if (FIELD_HEADER_SIZE + length > (uint32_t)bridge->FRAME_SIZE) {
            printf("DIB module field %d too large\n", (int)tag);
            return;
        }

        if (txFramePos + FIELD_HEADER_SIZE + length > (uint32_t)bridge->FRAME_SIZE) {
            exchangeFrame();
        }

        uint8_t *p = txFrame + txFramePos;
        memcpy(p, &tag, sizeof(tag));
        p += sizeof(tag);
        memcpy(p, &length, sizeof(length));
        p += sizeof(length);
        if (channelIndex) {
            *p++ = *channelIndex;
        }
        memcpy(p, value, valueLength);

        txFramePos += FIELD_HEADER_SIZE + length;
    }

    void onSpiIrq() override {
    }

    void onSpiDmaTransferCompleted(int status) override {
    }

    void onPowerDown() override {
        if (numPowerChannels > 0) {
            setTestResult(TEST_FAILED);
        }
    }

    void resync() override {
    }

    void writeUnsavedData() override {
    }

    int getSlotView(SlotViewType slotViewType, int slotIndex, int cursor) override {
        if (assets) {
            int pageId = getExternalAssetsPageId(assets, 1);
            if (pageId != EEZ_PAGE_ID_NONE) {
                return pageId;
            }
        }

        if (hasOnlyPowerChannels() && numPowerChannels == 1) {
            int isVert = persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_NUMERIC || persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_VERT_BAR;
            PowerChannel &channel = PowerChannel::get(cursor);

            if (slotViewType == SLOT_VIEW_TYPE_DEFAULT || slotViewType == SLOT_VIEW_TYPE_DEFAULT_2COL) {
                if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES && channel.powerChannelIndex == 1) {
                    if (persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_NUMERIC || persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_VERT_BAR) {
                        return PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_COUPLED_SERIES;
                    } else {
                        return PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_COUPLED_SERIES;
                    }
                } else if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL && channel.powerChannelIndex == 1) {
                    if (persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_NUMERIC || persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_VERT_BAR) {
                        return PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_COUPLED_PARALLEL;
                    } else {
                        return PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_COUPLED_PARALLEL;
                    }
                } else if (persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_NUMERIC) {
                    return channel.isOutputEnabled() ? PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_NUM_ON : PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_OFF;
                } else if (persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_VERT_BAR) {
                    return channel.isOutputEnabled() ? PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VBAR_ON : PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_OFF;
                } else if (persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_HORZ_BAR) {
                    return channel.isOutputEnabled() ? PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HBAR_ON : PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_OFF;
                } else if (persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_YT) {
                    return channel.isOutputEnabled() ? PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_YT_ON : PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_OFF;
                } else {
                    return isVert ? PAGE_ID_SLOT_ERROR : PAGE_ID_SLOT_ERROR;
                }
            }

            assert(slotViewType == SLOT_VIEW_TYPE_MAX);
            return PAGE_ID_POWER_CHANNEL_SLOT_MAX;
        }

        if (hasOnlyPowerChannels() && numPowerChannels == 2) {
            // TODO: DCM220 pages are used for now for all the modules with 2 power channels
            int isVert = persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_NUMERIC || persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_VERT_BAR;

            if (slotViewType == SLOT_VIEW_TYPE_DEFAULT || slotViewType == SLOT_VIEW_TYPE_DEFAULT_2COL) {
                return isVert ? PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_VERT : PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_HORZ;
            }

            assert(slotViewType == SLOT_VIEW_TYPE_MAX);
            return PAGE_ID_DIB_DCM220_SLOT_MAX;
        }

        return EEZ_PAGE_ID_NONE;
    }

    int getSlotSettingsPageId() override {
        if (assets) {
            int pageId = getExternalAssetsPageId(assets, 2);
            if (pageId != EEZ_PAGE_ID_NONE) {
                return pageId;
            }
            if (hasOnlyPowerChannels()) {
                return eez::gui::PAGE_ID_CH_SETTINGS;
            }
        }
        return EEZ_PAGE_ID_NONE;
    }

    int getLabelsAndColorsPageId() override {
        if (hasOnlyPowerChannels() && getTestResult() == TEST_OK) {
            if (numPowerChannels == 1) {
                return PAGE_ID_POWER_CHANNEL_LABELS_AND_COLORS;
            }
            if (numPowerChannels == 2) {
                return PAGE_ID_DIB_DCM220_LABELS_AND_COLORS;
            }
        }
        return EEZ_PAGE_ID_NONE;
    }

    void getFunctionGeneratorFrequencyInfo(int subchannelIndex, int resourceIndex, float &min, float &max, StepValues *stepValues) override {
        if (!isPowerChannel(subchannelIndex)) {
            Module::getFunctionGeneratorFrequencyInfo(subchannelIndex, resourceIndex, min, max, stepValues);
            return;
        }

        // TODO: get this from the metadata, these are DCP405 values
        min = 0.01f;
        max = 200.0f;

        if (stepValues) {
            static float values[] = { 0.01f, 0.1f, 1.0f, 10.0f };
            stepValues->values = values;
            stepValues->count = sizeof(values) / sizeof(float);
            stepValues->unit = UNIT_HERTZ;
        }
    }

    ////////////////////////////////////////////////////////////////////////
    // Power channels support (taken from PsuModule).
    // Methods which are also used for non power channels fall back to the
    // Module implementation when subchannelIndex is not a power channel.
    ////////////////////////////////////////////////////////////////////////

    void setEnabled(bool value) override;

    void resetPowerChannelProfileToDefaults(int powerChannelIndex, uint8_t *buffer) override;
    void getPowerChannelProfileParameters(int powerChannelIndex, uint8_t *buffer) override;
    void setPowerChannelProfileParameters(int powerChannelIndex, uint8_t *buffer, bool mismatch, int recallOptions, int &numTrackingChannels) override;
    bool writePowerChannelProfileProperties(psu::profile::WriteContext &ctx, const uint8_t *buffer) override;
    bool readPowerChannelProfileProperties(psu::profile::ReadContext &ctx, uint8_t *buffer) override;
    bool getProfileOutputEnable(uint8_t *buffer) override;
    float getProfileUSet(uint8_t *buffer) override;
    float getProfileISet(uint8_t *buffer) override;
    bool testAutoRecallValuesMatch(uint8_t *bufferRecall, uint8_t *bufferDefault) override;

    eez_err_t getLabel(const char *&label) override;
    eez_err_t setLabel(const char *label, int length = -1) override;
    eez_err_t getColor(uint8_t &color) override;
    eez_err_t setColor(uint8_t color) override;

    size_t getChannelLabelMaxLength(int subchannelIndex) override;
    const char *getChannelLabel(int subchannelIndex) override;
    const char *getDefaultChannelLabel(int subchannelIndex) override;

    eez_err_t getChannelLabel(int subchannelIndex, const char *&label) override;
    eez_err_t setChannelLabel(int subchannelIndex, const char *label, int length) override;

    uint8_t getChannelColor(int subchannelIndex) override;

    eez_err_t getChannelColor(int subchannelIndex, uint8_t &color) override;
    eez_err_t setChannelColor(int subchannelIndex, uint8_t color) override;

    bool getCalibrationConfiguration(int subchannelIndex, CalibrationConfiguration &calConf, int *err) override;
    bool setCalibrationConfiguration(int subchannelIndex, const CalibrationConfiguration &calConf, int *err) override;
    bool getCalibrationRemark(int subchannelIndex, const char *&calibrationRemark, int *err) override;
    bool getCalibrationDate(int subchannelIndex, uint32_t &calibrationDate, int *err) override;

    int getNumDlogResources(int subchannelIndex) override;
	DlogResourceType getDlogResourceType(int subchannelIndex, int resourceIndex) override;
	const char *getDlogResourceLabel(int subchannelIndex, int resourceIndex) override;

    int getNumFunctionGeneratorResources(int subchannelIndex) override;
    FunctionGeneratorResourceType getFunctionGeneratorResourceType(int subchannelIndex, int resourceIndex) override;
    bool getFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode &triggerMode, int *err) override;
    bool setFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode triggerMode, int *err) override;
    const char *getFunctionGeneratorResourceLabel(int subchannelIndex, int resourceIndex) override;
	void getFunctionGeneratorAmplitudeInfo(int subchannelIndex, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues) override;

	bool isMicroAmperAllowed(int subchannelIndex) override;
	bool isAmperAllowed(int subchannelIndex) override;

    ////////////////////////////////////////////////////////////////////////
    // Power channel operations dispatched from psu::channel_dispatcher,
    // see comment in index.h/struct Module.
    ////////////////////////////////////////////////////////////////////////

    bool outputEnable(int subchannelIndex, bool enable, int *err) override;

    bool isTrackingAllowed(int subchannelIndex, int couplingType, int *err) override;

    float getValuePrecision(int subchannelIndex, Unit unit, float value) override;
    float roundChannelValue(int subchannelIndex, Unit unit, float value) override;

    float getUSet(int subchannelIndex) override;
    float getUMon(int subchannelIndex) override;
    float getUMonLast(int subchannelIndex) override;
    float getUMonDac(int subchannelIndex) override;
    float getUMonDacLast(int subchannelIndex) override;
    float getULimit(int subchannelIndex) override;
    float getUMaxLimit(int subchannelIndex) override;
    float getUMin(int subchannelIndex) override;
    float getUDef(int subchannelIndex) override;
    float getUMax(int subchannelIndex) override;
    float getUMaxOvpLimit(int subchannelIndex) override;
    float getUMaxOvpLevel(int subchannelIndex) override;
    float getUProtectionLevel(int subchannelIndex) override;
    void setVoltageEx(int subchannelIndex, float voltage) override;
    void setVoltageStep(int subchannelIndex, float voltageStep) override;
    void setVoltageLimit(int subchannelIndex, float limit) override;
    void setOvpParameters(int subchannelIndex, int state, int type, float level, float delay) override;
    void setOvpState(int subchannelIndex, int state) override;
    void setOvpType(int subchannelIndex, int type) override;
    void setOvpLevel(int subchannelIndex, float level) override;
    void setOvpDelay(int subchannelIndex, float delay) override;

    float getISet(int subchannelIndex) override;
    float getIMon(int subchannelIndex) override;
    float getIMonLast(int subchannelIndex) override;
    float getIMonDac(int subchannelIndex) override;
    float getILimit(int subchannelIndex) override;
    float getIMaxLimit(int subchannelIndex) override;
    float getIMin(int subchannelIndex) override;
    float getIDef(int subchannelIndex) override;
    float getIMax(int subchannelIndex) override;
    void setCurrentEx(int subchannelIndex, float current) override;
    void setCurrentStep(int subchannelIndex, float currentStep) override;
    void setCurrentLimit(int subchannelIndex, float limit) override;
    void setOcpParameters(int subchannelIndex, int state, float delay) override;
    void setOcpState(int subchannelIndex, int state) override;
    void setOcpDelay(int subchannelIndex, float delay) override;

    float getPowerLimit(int subchannelIndex) override;
    float getPowerMaxLimit(int subchannelIndex) override;
    float getPowerDefaultLimit(int subchannelIndex) override;
    float getPowerProtectionLevel(int subchannelIndex) override;
    void setPowerLimit(int subchannelIndex, float limit) override;

    float getOppLevel(int subchannelIndex) override;
    float getOppMinLevel(int subchannelIndex) override;
    float getOppMaxLevel(int subchannelIndex) override;
    float getOppDefaultLevel(int subchannelIndex) override;
    void setOppParameters(int subchannelIndex, int state, float level, float delay) override;
    void setOppState(int subchannelIndex, int state) override;
    void setOppLevel(int subchannelIndex, float level) override;
    void setOppDelay(int subchannelIndex, float delay) override;

    void setVoltageRampDuration(int subchannelIndex, float duration) override;
    void setCurrentRampDuration(int subchannelIndex, float duration) override;
    void setOutputDelayDuration(int subchannelIndex, float duration) override;

    void outputEnableOnNextSync(int subchannelIndex, bool enable) override;

    void calibrationEnable(int subchannelIndex, bool enable) override;
    void remoteSensingEnable(int subchannelIndex, bool enable) override;

    bool isTripped(int subchannelIndex, int &powerChannelIndex) override;
    bool isSignificantInputVoltageDetectedWhenChannellIsOff(int subchannelIndex, int &powerChannelIndex) override;
    bool isErrorInputVoltageDetectedWhenChannellIsOff(int subchannelIndex, int &powerChannelIndex) override;
    void clearProtection(int subchannelIndex) override;
    void clearOvpProtection(int subchannelIndex) override;
    void clearOcpProtection(int subchannelIndex) override;
    void clearOppProtection(int subchannelIndex) override;
    void clearOtpProtection(int subchannelIndex) override;
    void disableProtection(int subchannelIndex) override;

    bool isOvpTripped(int subchannelIndex) override;
    bool isOcpTripped(int subchannelIndex) override;
    bool isOppTripped(int subchannelIndex) override;
    bool isOtpTripped(int subchannelIndex) override;

    void setOtpParameters(int subchannelIndex, int state, float level, float delay) override;

    void setDisplayViewSettings(int subchannelIndex, void *displayValues, float ytViewRate) override;

    TriggerMode getVoltageTriggerMode(int subchannelIndex) override;
    void setVoltageTriggerMode(int subchannelIndex, TriggerMode mode) override;
    TriggerMode getCurrentTriggerMode(int subchannelIndex) override;
    void setCurrentTriggerMode(int subchannelIndex, TriggerMode mode) override;

    bool getTriggerOutputState(int subchannelIndex) override;
    void setTriggerOutputState(int subchannelIndex, bool enable) override;

    int getTriggerOnListStop(int subchannelIndex) override;
    void setTriggerOnListStop(int subchannelIndex, int value) override;

    float getTriggerVoltage(int subchannelIndex) override;
    void setTriggerVoltage(int subchannelIndex, float value) override;
    float getTriggerCurrent(int subchannelIndex) override;
    void setTriggerCurrent(int subchannelIndex, float value) override;

    void setDwellList(int subchannelIndex, float *list, uint16_t listLength) override;
    void setVoltageList(int subchannelIndex, float *list, uint16_t listLength) override;
    void setCurrentList(int subchannelIndex, float *list, uint16_t listLength) override;
    void setListCount(int subchannelIndex, uint16_t value) override;

    void setCurrentRangeSelectionMode(int subchannelIndex, int mode) override;
    void enableAutoSelectCurrentRange(int subchannelIndex, bool enable) override;

    int getPowerChannelIndex(int subchannelIndex) override;
    const void *getChannelParams(int subchannelIndex) override;
    float getUMonAdc(int subchannelIndex) override;
    float getIMonAdc(int subchannelIndex) override;
    bool isOutputEnabled(int subchannelIndex) override;
    void remoteProgrammingEnable(int subchannelIndex, bool enable) override;
    bool isRemoteProgrammingEnabled(int subchannelIndex) override;
    bool isRemoteSensingEnabled(int subchannelIndex) override;
    bool isCalibrationEnabled(int subchannelIndex) override;
    bool isCalibrationExists(int subchannelIndex) override;
    bool isVoltageCalibrationExists(int subchannelIndex) override;
    bool isCurrentCalibrationExists(int subchannelIndex, uint8_t currentRange) override;
    bool isTrackingEnabled(int subchannelIndex) override;
    bool isTestFailed(int subchannelIndex) override;
    bool isChannelOk(int subchannelIndex) override;
    bool isChannelTripped(int subchannelIndex) override;
    bool isPowerOk(int subchannelIndex) override;
    bool hasSupportForCurrentDualRange(int subchannelIndex) override;
    bool isAutoSelectCurrentRangeEnabled(int subchannelIndex) override;
    int getCurrentRangeSelectionMode(int subchannelIndex) override;
    uint8_t getCurrentCurrentRange(int subchannelIndex) override;
    float getDualRangeMax(int subchannelIndex) override;
    void setCurrentRange(int subchannelIndex, uint8_t currentRange) override;
    bool isVoltageWithinRange(int subchannelIndex, float u) override;
    bool isVoltageLimitExceeded(int subchannelIndex, float u) override;
    bool isCurrentWithinRange(int subchannelIndex, float i) override;
    bool isCurrentLimitExceeded(int subchannelIndex, float i) override;
    bool isPowerLimitExceeded(int subchannelIndex, float u, float i, int *err) override;
    bool isMaxCurrentLimited(int subchannelIndex) override;
    int getMaxCurrentLimitCause(int subchannelIndex) override;
    const void *getUValue(int subchannelIndex) override;
    const void *getIValue(int subchannelIndex) override;
    float getCurrentLimit(int subchannelIndex) override;
    float getVoltageStep(int subchannelIndex) override;
    float getCurrentStep(int subchannelIndex) override;
    void setVoltageStepRaw(int subchannelIndex, float step) override;
    void setCurrentStepRaw(int subchannelIndex, float step) override;
    float getVoltageRampDuration(int subchannelIndex) override;
    float getCurrentRampDuration(int subchannelIndex) override;
    float getOutputDelayDuration(int subchannelIndex) override;
    int getMode(int subchannelIndex) override;
    const char *getModeStr(int subchannelIndex) override;
    int getAdvancedOptionsPageId(int subchannelIndex) override;
    int getOvpState(int subchannelIndex) override;
    int getOvpType(int subchannelIndex) override;
    float getOvpDelay(int subchannelIndex) override;
    int getOcpState(int subchannelIndex) override;
    float getOcpDelay(int subchannelIndex) override;
    int getOppState(int subchannelIndex) override;
    float getOppDelay(int subchannelIndex) override;
    void getDisplayValues(int subchannelIndex, void *outDisplayValues) override;
    float getDisplayValueRange(int subchannelIndex, int displayValueIndex) override;
    float getDisplayValueMaxRange(int subchannelIndex, int displayValueIndex) override;
    float getYtViewRate(int subchannelIndex) override;
    void getPowerStepValues(int subchannelIndex, StepValues *stepValues) override;
    void setPowerEncoderMode(int subchannelIndex, EncoderMode encoderMode) override;
    void resetChannelHistory(int subchannelIndex) override;
    uint32_t getCurrentHistoryValuePosition(int subchannelIndex) override;
    void setChannelOperBits(int subchannelIndex, int bitMask, bool on) override;
    void setChannelQuesBits(int subchannelIndex, int bitMask, bool on) override;

#ifdef EEZ_PLATFORM_SIMULATOR
    void setLoadEnabled(int subchannelIndex, bool state) override;
    void setLoad(int subchannelIndex, float load) override;
    bool getLoadEnabled(int subchannelIndex) override;
    float getLoad(int subchannelIndex) override;
    float getVoltProgExt(int subchannelIndex) override;
    void setVoltProgExt(int subchannelIndex, float value) override;
#endif

    void dumpDebugVariables(int subchannelIndex, void *context) override;

private:
    // Sends queued fields and handles fields received from the module.
    //
    // Fixed frame size bridge: frame is sent even if there are no queued
    // fields, unused rest of the frame is zero filled (BB3P_FIELD_TAG_NONE),
    // and one frame is received.
    //
    // Variable frame size bridge: frame is sent only if there are queued
    // fields and all the frames received so far are handled.
    void exchangeFrame() {
        if (!txFrame) {
            return;
        }

        queueOutputEnableFields();

        static int max_txFrameSize = 0;
        if (txFramePos > max_txFrameSize) {
            max_txFrameSize = txFramePos;
            printf("Max tx frame pos = %d\n", (int)max_txFrameSize);
        }

        if (bridge->VARIABLE_FRAME_SIZE) {
            if (txFramePos > 0) {
                reportTransmitResult(bridge->send(bridgeContext, txFrame, txFramePos) == 0);
            }

            memset(txFrame, 0, bridge->FRAME_SIZE);
            txFramePos = 0;

            int rxFrameLength;
            while ((rxFrameLength = bridge->receive(bridgeContext, rxFrame, bridge->FRAME_SIZE, 0)) > 0) {
                onFrameReceived(rxFrameLength);
            }
            if (rxFrameLength < 0) {
                reportTransmitResult(false);
            }
            return;
        }

        bool ok = transmit(txFrame, rxFrame);

        memset(txFrame, 0, bridge->FRAME_SIZE);
        txFramePos = 0;

        if (ok) {
            onFrameReceived(bridge->FRAME_SIZE);
        }
    }

    // Received frame contains fields (tag, length, data) until
    // BB3P_FIELD_TAG_NONE or the end of the frame. Each field must fit in one
    // frame.
    void onFrameReceived(uint32_t frameLength) {
        rxRateBytes += frameLength;

        uint32_t pos = 0;
        while (pos + FIELD_HEADER_SIZE <= frameLength) {
            uint16_t tag;
            uint32_t length;
            memcpy(&tag, rxFrame + pos, sizeof(tag));
            memcpy(&length, rxFrame + pos + sizeof(tag), sizeof(length));

            if (tag == BB3P_FIELD_TAG_NONE) {
                break;
            }

            pos += FIELD_HEADER_SIZE;

            if (length > frameLength - pos) {
                printf("Invalid DIB module field %d length: %u\n", (int)tag, (unsigned)length);
                break;
            }

            if (isPowerChannelFieldTag(tag)) {
                // channel index (u8) is before the field value
                if (length >= sizeof(uint8_t)) {
                    uint8_t channelIndex = rxFrame[pos];
                    DibChannel *channel = findChannel(channelIndex);
                    if (channel && channel->channelType == DIB_CHANNEL_TYPE_POWER) {
                        if (tag == BB3P_FIELD_TAG_POWER_ADC_VALUES) {
                            onAdcValuesReceived(rxFrame + pos + sizeof(uint8_t), length - sizeof(uint8_t));
                        }
                        static_cast<GenericPowerChannel *>(channel)->onFieldReceived(
                            tag, rxFrame + pos + sizeof(uint8_t), length - sizeof(uint8_t));
                    }
                }
            } else if (tag == BB3P_FIELD_TAG_DIB_SYNC_ACK) {
                uint32_t seq;
                if (length == sizeof(seq)) {
                    memcpy(&seq, rxFrame + pos, sizeof(seq));
                    if (seq == dibSyncSeq) {
                        dibSyncAckReceived = true;
                    }
                }
            } else if (tag == BB3P_FIELD_TAG_DIAG_ADC_SPS_RATE || tag == BB3P_FIELD_TAG_DIAG_ADC_SAMPLES_SKIPPED) {
                onDiagFieldReceived(tag, rxFrame + pos, length);
            }

            pos += length;
        }

        static uint32_t max_rxFrameSize = 0;
        if (pos > max_rxFrameSize) {
            max_rxFrameSize = pos;
            printf("Max rx frame pos = %d\n", (int)max_rxFrameSize);
        }        
    }

    // Diagnostic values are shown on the same debug page as for DCP405 (see
    // dib-dcp405/sync.cpp), which exists only for DIB1.
    // BB3P_FIELD_TAG_DIAG_SPI_TRANSFER_RATE is ignored,
    // g_debug_dib1_transfer_rate shows received data rate instead (see
    // updateRxRates).
    void onDiagFieldReceived(uint16_t tag, const uint8_t *value, uint32_t valueLength) {
        uint32_t diagValue;
        if (slotIndex != 0 || valueLength != sizeof(diagValue)) {
            return;
        }
        memcpy(&diagValue, value, sizeof(diagValue));
        if (tag == BB3P_FIELD_TAG_DIAG_ADC_SPS_RATE) {
            g_debug_dib1_adc_sps_rate = diagValue;
        } else {
            g_debug_dib1_adc_samples_skipped = diagValue;
        }
    }

    // Value is the number of pairs N (uint16_t) followed by N pairs of U_MON
    // and I_MON (int32_t each).
    void onAdcValuesReceived(const uint8_t *value, uint32_t valueLength) {
        uint16_t numPairs;
        if (valueLength < sizeof(numPairs)) {
            printf("Invalid DIB module ADC values field length: %u\n", (unsigned)valueLength);
            return;
        }
        memcpy(&numPairs, value, sizeof(numPairs));
        // if (valueLength != sizeof(numPairs) + numPairs * 2 * sizeof(int32_t)) {
        //     printf("Invalid DIB module ADC values field length: %u\n", (unsigned)valueLength);
        //     return;
        // }
        rxRateAdcValuePairs += numPairs;
    }

    // Once per second stores the rate of data (frame bytes) received from the
    // module in KB/s and the rate of received U_MON and I_MON pairs per second.
    void updateRxRates() {
        uint32_t elapsed = millis() - rxRateStartTime;
        if (elapsed < 1000) {
            return;
        }
        if (slotIndex == 0) {
            g_debug_dib1_transfer_rate = (uint32_t)((uint64_t)rxRateBytes * 1000 / elapsed / 1024);
            g_debug_dib1_adc_sps_rx_rate = (uint32_t)((uint64_t)rxRateAdcValuePairs * 1000 / elapsed);
        }
        rxRateBytes = 0;
        rxRateAdcValuePairs = 0;
        rxRateStartTime += elapsed;
    }

    static bool isPowerChannelFieldTag(uint16_t tag) {
        return tag >= BB3P_FIELD_TAG_POWER_FLAGS_OUTPUT && tag <= BB3P_FIELD_TAG_POWER_ADC_VALUES;
    }

    bool transmit(uint8_t *txFrame, uint8_t *rxFrame) {
        return reportTransmitResult(bridge->transmit(bridgeContext, txFrame, rxFrame, bridge->FRAME_SIZE) == 0);
    }

    // Queues output enable flags of the power channels that changed.
    void queueOutputEnableFields() {
        for (uint32_t i = 0; i < numChannels; i++) {
            if (channels[i]->channelType == DIB_CHANNEL_TYPE_POWER) {
                GenericPowerChannel *powerChannel = (GenericPowerChannel *)channels[i];
                powerChannel->sync.setOutputEnable(powerChannel->isOutputEnabled());
            }
        }
    }

    bool reportTransmitResult(bool ok) {
        if (!ok) {
            // transmit is called every tick, report only the first of consecutive failures
            if (!transmitFailed) {
                printf("DIB module transmit failed\n");
                transmitFailed = true;
            }
            return false;
        }
        transmitFailed = false;
        return true;
    }

    // Receives the next frame into rxFrame while reading the assets. With
    // fixed frame size bridge an empty frame is sent to get it. Returns
    // received frame length, 0 if there is no frame received within timeoutMs
    // (variable frame size bridge only) or -1 on error.
    int receiveAssetsFrame(uint32_t timeoutMs) {
        if (bridge->VARIABLE_FRAME_SIZE) {
            int rxFrameLength = bridge->receive(bridgeContext, rxFrame, bridge->FRAME_SIZE, timeoutMs);
            return reportTransmitResult(rxFrameLength >= 0) ? rxFrameLength : -1;
        }
        return transmit(txFrame, rxFrame) ? (int)bridge->FRAME_SIZE : -1;
    }

    // Assets are requested by sending an empty assets field (tag with zero
    // length) in the first frame. The module responds, starting in one of the
    // following frames, with the assets field (tag, length, data) which can span
    // multiple frames. Until the assets field is received, all the other fields
    // are ignored, for up to ASSETS_RESPONSE_TIMEOUT_MS. Assets field data
    // continues from the start of each following frame. Unused rest of the last
    // frame is zero filled. With variable frame size bridge the request frame
    // contains only the assets field and the frames with the response can be
    // of any size.
    Assets *readAssets() {
        Assets *assets = nullptr;

        uint8_t *assetsData = nullptr;

        uint16_t requestTag = BB3P_FIELD_TAG_ASSETS;
        memcpy(txFrame, &requestTag, sizeof(requestTag));
        bool ok;
        if (bridge->VARIABLE_FRAME_SIZE) {
            ok = reportTransmitResult(bridge->send(bridgeContext, txFrame, FIELD_HEADER_SIZE) == 0);
        } else {
            ok = transmit(txFrame, rxFrame);
        }

        // all the following frames sent to the module are empty
        memset(txFrame, 0, bridge->FRAME_SIZE);

        bool found = false;
        uint32_t length = 0;
        uint32_t framePos = 0;
        int rxFrameLength = 0;
        uint32_t requestTime = millis();
        while (ok && !found) {
            uint32_t elapsed = millis() - requestTime;
            if (elapsed >= ASSETS_RESPONSE_TIMEOUT_MS) {
                break;
            }

            rxFrameLength = receiveAssetsFrame(ASSETS_RESPONSE_TIMEOUT_MS - elapsed);
            ok = rxFrameLength >= 0;

            // look for the assets field, skip all the other fields
            framePos = 0;
            while (ok && framePos + FIELD_HEADER_SIZE <= (uint32_t)rxFrameLength) {
                uint16_t tag;
                memcpy(&tag, rxFrame + framePos, sizeof(tag));
                memcpy(&length, rxFrame + framePos + sizeof(tag), sizeof(length));
                framePos += FIELD_HEADER_SIZE;

                if (tag == BB3P_FIELD_TAG_ASSETS) {
                    found = true;
                    break;
                }

                if (tag == BB3P_FIELD_TAG_NONE || length > (uint32_t)rxFrameLength - framePos) {
                    break;
                }
                framePos += length;
            }
        }

        if (!ok) {
            // already reported
        } else if (!found) {
            printf("Missing assets field in DIB module\n");
        } else if (length == 0 || length > MAX_ASSETS_SIZE) {
            printf("Invalid assets field length in DIB module: %u\n", (unsigned)length);
        } else if (!(assetsData = (uint8_t *)malloc(length))) {
            printf("Memory allocation failed in DIB module for assets\n");
        } else {
            uint32_t assetsPos = 0;
            while (true) {
                uint32_t n = length - assetsPos;
                if (n > (uint32_t)rxFrameLength - framePos) {
                    n = (uint32_t)rxFrameLength - framePos;
                }
                memcpy(assetsData + assetsPos, rxFrame + framePos, n);
                assetsPos += n;

                if (assetsPos == length) {
                    assets = loadExternalAssets(assetsData, length, nullptr);
                    if (!assets) {
                        printf("Failed to load assets from DIB module\n");
                    }
                    break;
                }

                rxFrameLength = receiveAssetsFrame(ASSETS_FRAME_TIMEOUT_MS);
                if (rxFrameLength <= 0) {
                    if (rxFrameLength == 0) {
                        printf("DIB module assets frame timeout\n");
                    }
                    break;
                }
                framePos = 0;
            }
        }

        // use global free, eez::free belongs to the eez allocator
        ::free(assetsData);

        return assets;
    }

    static void printChannelMetadata(DibChannelMetadata *channelMetadata, int subchannelIndex) {
        printf("Channel @n%02d\n", subchannelIndex + 1);

        if (channelMetadata->type == DIB_CHANNEL_TYPE_POWER) {
            printf("\tType: POWER\n");

            PowerChannelMetadata *powerChannelMetadata = (PowerChannelMetadata *)channelMetadata;

            static const Flag FEATURE_FLAGS[] = {
                { CH_FEATURE_VOLT, "VOLT" },
                { CH_FEATURE_CURRENT, "CURRENT" },
                { CH_FEATURE_POWER, "POWER" },
                { CH_FEATURE_OE, "OE" },
                { CH_FEATURE_RPROG, "RPROG" },
                { CH_FEATURE_RPOL, "RPOL" },
                { CH_FEATURE_CURRENT_DUAL_RANGE, "CURRENT_DUAL_RANGE" },
                { CH_FEATURE_HW_OVP, "HW_OVP" },
                { CH_FEATURE_COUPLING, "COUPLING" },
                { CH_FEATURE_DINPUT, "DINPUT" },
                { CH_FEATURE_DOUTPUT, "DOUTPUT" },
                { 0, nullptr }
            };
            printFlags("FEATURES", powerChannelMetadata->FEATURES, FEATURE_FLAGS);

            printf("\tU_MIN: %f\n", powerChannelMetadata->U_MIN);
            printf("\tU_DEF: %f\n", powerChannelMetadata->U_DEF);
            printf("\tU_MAX: %f\n", powerChannelMetadata->U_MAX);
            
            printf("\tU_MIN_STEP: %f\n", powerChannelMetadata->U_MIN_STEP);
            printf("\tU_DEF_STEP: %f\n", powerChannelMetadata->U_DEF_STEP);
            printf("\tU_MAX_STEP: %f\n", powerChannelMetadata->U_MAX_STEP);

            printf("\tI_MIN: %f\n", powerChannelMetadata->I_MIN);
            printf("\tI_DEF: %f\n", powerChannelMetadata->I_DEF);
            printf("\tI_MAX: %f\n", powerChannelMetadata->I_MAX);
            
            printf("\tI_MON_MIN: %f\n", powerChannelMetadata->I_MON_MIN);

            printf("\tI_MIN_STEP: %f\n", powerChannelMetadata->I_MIN_STEP);
            printf("\tI_DEF_STEP: %f\n", powerChannelMetadata->I_DEF_STEP);
            printf("\tI_MAX_STEP: %f\n", powerChannelMetadata->I_MAX_STEP);

            printf("\tI_LOW_RANGE_MAX: %f\n", powerChannelMetadata->I_LOW_RANGE_MAX);

            printFloatList("U_CAL_POINTS", powerChannelMetadata->U_CAL_POINTS);
            printf("\tU_CAL_I_SET: %f\n", powerChannelMetadata->U_CAL_I_SET);

            printFloatList("I_CAL_POINTS", powerChannelMetadata->I_CAL_POINTS);
            printf("\tI_CAL_U_SET: %f\n", powerChannelMetadata->I_CAL_U_SET);

            printFloatList("I_LOW_RANGE_CAL_POINTS", powerChannelMetadata->I_LOW_RANGE_CAL_POINTS);
            printf("\tI_LOW_RANGE_CAL_U_SET: %f\n", powerChannelMetadata->I_LOW_RANGE_CAL_U_SET);

            static const Flag PROTECTION_FLAGS[] = {
                { OVP_DEFAULT_STATE, "OVP" },
                { OCP_DEFAULT_STATE, "OCP" },
                { OPP_DEFAULT_STATE, "OPP" },
                { 0, nullptr }
            };
            printFlags("PROTECTION_DEFAULT_STATE", powerChannelMetadata->PROTECTION_DEFAULT_STATE, PROTECTION_FLAGS);

            printf("\tOVP_MIN_DELAY: %f\n", powerChannelMetadata->OVP_MIN_DELAY);
            printf("\tOVP_DEFAULT_DELAY: %f\n", powerChannelMetadata->OVP_DEFAULT_DELAY);
            printf("\tOVP_MAX_DELAY: %f\n", powerChannelMetadata->OVP_MAX_DELAY);

            printf("\tOCP_MIN_DELAY: %f\n", powerChannelMetadata->OCP_MIN_DELAY);
            printf("\tOCP_DEFAULT_DELAY: %f\n", powerChannelMetadata->OCP_DEFAULT_DELAY);
            printf("\tOCP_MAX_DELAY: %f\n", powerChannelMetadata->OCP_MAX_DELAY);

            printf("\tOPP_MIN_DELAY: %f\n", powerChannelMetadata->OPP_MIN_DELAY);
            printf("\tOPP_DEFAULT_DELAY: %f\n", powerChannelMetadata->OPP_DEFAULT_DELAY);
            printf("\tOPP_MAX_DELAY: %f\n", powerChannelMetadata->OPP_MAX_DELAY);
            printf("\tOPP_MIN_LEVEL: %f\n", powerChannelMetadata->OPP_MIN_LEVEL);
            printf("\tOPP_DEFAULT_LEVEL: %f\n", powerChannelMetadata->OPP_DEFAULT_LEVEL);

            printf("\tPTOT: %f\n", powerChannelMetadata->PTOT);

            printf("\tU_RESOLUTION: %f\n", powerChannelMetadata->U_RESOLUTION);
            printf("\tU_RESOLUTION_DURING_CALIBRATION: %f\n", powerChannelMetadata->U_RESOLUTION_DURING_CALIBRATION);
            printf("\tI_RESOLUTION: %f\n", powerChannelMetadata->I_RESOLUTION);
            printf("\tI_RESOLUTION_DURING_CALIBRATION: %f\n", powerChannelMetadata->I_RESOLUTION_DURING_CALIBRATION);
            printf("\tI_LOW_RESOLUTION: %f\n", powerChannelMetadata->I_LOW_RESOLUTION);
            printf("\tI_LOW_RESOLUTION_DURING_CALIBRATION: %f\n", powerChannelMetadata->I_LOW_RESOLUTION_DURING_CALIBRATION);
            printf("\tP_RESOLUTION: %f\n", powerChannelMetadata->P_RESOLUTION);

            printf("\tVOLTAGE_GND_OFFSET: %f\n", powerChannelMetadata->VOLTAGE_GND_OFFSET);
            printf("\tCURRENT_GND_OFFSET: %f\n", powerChannelMetadata->CURRENT_GND_OFFSET);

            printf("\tCALIBRATION_DATA_TOLERANCE_PERCENT: %f\n", powerChannelMetadata->CALIBRATION_DATA_TOLERANCE_PERCENT);
            printf("\tCALIBRATION_MID_TOLERANCE_PERCENT: %f\n", powerChannelMetadata->CALIBRATION_MID_TOLERANCE_PERCENT);

            printf("\tMON_REFRESH_RATE_MS: %u\n", (unsigned int)powerChannelMetadata->MON_REFRESH_RATE_MS);

            printf("\tU_RAMP_DURATION_MIN_VALUE: %f\n", powerChannelMetadata->U_RAMP_DURATION_MIN_VALUE);

            printf("\tOCP_TRIP_LEVEL_PERCENT: %f\n", powerChannelMetadata->OCP_TRIP_LEVEL_PERCENT);
            printf("\tOCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE: %f\n", powerChannelMetadata->OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE);
            printf("\tOCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE: %f\n", powerChannelMetadata->OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE);
        } else if (channelMetadata->type == DIB_CHANNEL_TYPE_DIGITAL_INPUT) {
            printf("\tType: DIGITAL_INPUT\n");
        } else if (channelMetadata->type == DIB_CHANNEL_TYPE_DIGITAL_OUTPUT) {
            printf("\tType: DIGITAL_OUTPUT\n");
        } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ANALOG_INPUT) {
            printf("\tType: ANALOG_INPUT\n");
        } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ANALOG_OUTPUT) {
            printf("\tType: ANALOG_OUTPUT\n");
        } else if (channelMetadata->type == DIB_CHANNEL_TYPE_PWM_SOURCE) {
            printf("\tType: PWM_SOURCE\n");

            PWMSourceChannelMetadata *pwmSourceChannelMetadata = (PWMSourceChannelMetadata *)channelMetadata;

            printf("\tMIN_FREQUENCY: %f\n", pwmSourceChannelMetadata->MIN_FREQUENCY);
            printf("\tMAX_FREQUENCY: %f\n", pwmSourceChannelMetadata->MAX_FREQUENCY);
        } else if (channelMetadata->type == DIB_CHANNEL_TYPE_RELAY) {
            printf("\tType: RELAY\n");
        } else if (channelMetadata->type == DIB_CHANNEL_TYPE_ROUTE) {
            printf("\tType: ROUTE\n");
        } else if (channelMetadata->type == DIB_CHANNEL_TYPE_TEMPERATURE) {
            printf("\tType: TEMPERATURE\n");
        } else if (channelMetadata->type == DIB_CHANNEL_TYPE_USER) {
            printf("\tType: USER\n");
        } else {
            printf("\tType: UNKNOWN\n");
        }
    }

    struct Flag {
        uint32_t mask;
        const char *name;
    };

    static void printFlags(const char *name, uint32_t value, const Flag *flags) {
        printf("\t%s: ", name);
        bool first = true;
        for (const Flag *flag = flags; flag->name; flag++) {
            if (value & flag->mask) {
                printf(first ? "%s" : " | %s", flag->name);
                first = false;
            }
        }
        printf("\n");
    }

    static void printFloatList(const char *name, const ListOfFundamentalType<float> &list) {
        printf("\t%s: ", name);
        for (uint32_t i = 0; i < list.count; i++) {
            printf(i > 0 ? ", %f" : "%f", list[i]);
        }
        printf("\n");
    }
};

////////////////////////////////////////////////////////////////////////////////

void PowerChannelSync::sendField(uint16_t tag, const void *value, uint32_t valueLength) {
    GenericModule *module = (GenericModule *)g_slots[channel.channelAddress.slotIndex];
    module->sendChannelField(channel.channelAddress.subchannelIndex, tag, value, valueLength);
}

////////////////////////////////////////////////////////////////////////////////

void GenericModule::setEnabled(bool value) {
    if (enabled != value) {
        if (enabled) {
            for (unsigned i = 0; i < numChannels; i++) {
                if (channels[i]->channelType == DIB_CHANNEL_TYPE_POWER) {
                    GenericPowerChannel &channel = *(GenericPowerChannel *)channels[i];
                    if (channel.isOk()) {
                        if (channel.powerChannelIndex < 2 && (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
                            channel_dispatcher::setCouplingType(channel_dispatcher::COUPLING_TYPE_NONE, nullptr);
                        }

                        channel.setVoltage(channel.params.U_MIN);
                        channel.setCurrent(channel.params.I_MIN);
                        channel_dispatcher::outputEnable(channel.channelAddress, false, nullptr);
                        channel.onPowerDown();
                    }
                }
            }
        }

        Module::setEnabled(value);

        if (enabled) {
            initChannels();

            for (unsigned i = 0; i < numChannels; i++) {
                if (channels[i]->channelType == DIB_CHANNEL_TYPE_POWER) {
                    GenericPowerChannel &channel = *(GenericPowerChannel *)channels[i];
                    channel.test();

                    if (channel.isOk()) {
                        channel.setVoltage(channel.params.U_MIN);
                        channel.setCurrent(channel.params.I_MIN);
                        channel_dispatcher::outputEnable(channel.channelAddress, false, nullptr);
                    }
                }
            }
        }
    }
}

void GenericModule::resetPowerChannelProfileToDefaults(int powerChannelIndex, uint8_t *buffer) {
    auto &channel = PowerChannel::get(powerChannelIndex);
    auto parameters = (PowerChannelProfileParameters *)buffer;

    parameters->flags.output_enabled = 0;
    parameters->flags.sense_enabled = 0;

    parameters->flags.rprog_enabled = 0;

    parameters->flags.u_state = channel.params.OVP_DEFAULT_STATE;
    if (channel.params.features & CH_FEATURE_HW_OVP) {
        parameters->flags.u_type = 1; // HW
    } else {
        parameters->flags.u_type = 0; // SW
    }    
    parameters->flags.i_state = channel.params.OCP_DEFAULT_STATE;
    parameters->flags.p_state = channel.params.OPP_DEFAULT_STATE;

    parameters->u_set = channel.params.U_MIN;
    parameters->u_step = channel.params.U_DEF_STEP;
    parameters->u_limit = channel.u.max;

    parameters->i_set = channel.params.I_MIN;
    parameters->i_step = channel.params.I_DEF_STEP;
    parameters->i_limit = channel.i.max;

    parameters->p_limit = channel.roundChannelValue(UNIT_WATT, channel.params.PTOT);

    parameters->u_delay = channel.params.OVP_DEFAULT_DELAY;
    parameters->u_level = channel.u.max;
    parameters->i_delay = channel.params.OCP_DEFAULT_DELAY;
    parameters->p_delay = channel.params.OPP_DEFAULT_DELAY;
    parameters->p_level = channel.params.OPP_DEFAULT_LEVEL;

    parameters->displayValues[0].type = DISPLAY_VALUE_VOLTAGE;
	parameters->displayValues[0].scale = DISPLAY_VALUE_SCALE_LIMIT;

	parameters->displayValues[1].type = DISPLAY_VALUE_CURRENT;
	parameters->displayValues[1].scale = DISPLAY_VALUE_SCALE_LIMIT;
	
	parameters->ytViewRate = GUI_YT_VIEW_RATE_DEFAULT;

#ifdef EEZ_PLATFORM_SIMULATOR
    parameters->load_enabled = 0;
    parameters->load = 0;
    parameters->voltProgExt = 0;
#endif

    parameters->flags.u_triggerMode = TRIGGER_MODE_FIXED;
    parameters->flags.i_triggerMode = TRIGGER_MODE_FIXED;
    parameters->flags.triggerOutputState = 1;
    parameters->flags.triggerOnListStop = TRIGGER_ON_LIST_STOP_OUTPUT_OFF;
    parameters->u_triggerValue = channel.params.U_MIN;
    parameters->i_triggerValue = channel.params.I_MIN;
    parameters->listCount = 0;

    parameters->flags.currentRangeSelectionMode = CURRENT_RANGE_SELECTION_USE_BOTH;
    parameters->flags.autoSelectCurrentRange = 0;

    parameters->flags.trackingEnabled = 0;

    parameters->u_rampDuration = RAMP_DURATION_DEF_VALUE_U;
    parameters->i_rampDuration = RAMP_DURATION_DEF_VALUE_I;

    parameters->outputDelayDuration = 0;
    
    *parameters->label = 0;
    parameters->color = 0;
}

void GenericModule::getPowerChannelProfileParameters(int powerChannelIndex, uint8_t *buffer) {
    assert(sizeof(PowerChannelProfileParameters) < MAX_CHANNEL_PARAMETERS_SIZE);

    auto &channel = PowerChannel::get(powerChannelIndex);
    auto parameters = (PowerChannelProfileParameters *)buffer;

    parameters->flags.output_enabled = channel.flags.outputEnabled;
    parameters->flags.sense_enabled = channel.flags.senseEnabled;

    if (channel.params.features & CH_FEATURE_RPROG) {
        parameters->flags.rprog_enabled = channel.flags.rprogEnabled;
    } else {
        parameters->flags.rprog_enabled = 0;
    }

    parameters->flags.u_state = channel.prot_conf.flags.u_state;
    parameters->flags.u_type = channel.prot_conf.flags.u_type;
    parameters->flags.i_state = channel.prot_conf.flags.i_state;
    parameters->flags.p_state = channel.prot_conf.flags.p_state;

    parameters->u_set = channel.getUSet();
    parameters->u_step = channel.u.step;
    parameters->u_limit = channel.u.limit;

    parameters->i_set = channel.getISet();
    parameters->i_step = channel.i.step;
    parameters->i_limit = channel.i.limit;

    parameters->p_limit = channel.p_limit;

    parameters->u_delay = channel.prot_conf.u_delay;
    parameters->u_level = channel.prot_conf.u_level;
    parameters->i_delay = channel.prot_conf.i_delay;
    parameters->p_delay = channel.prot_conf.p_delay;
    parameters->p_level = channel.prot_conf.p_level;

    parameters->displayValues[0] = channel.displayValues[0];
    parameters->displayValues[1] = channel.displayValues[1];
    parameters->ytViewRate = channel.ytViewRate;

#ifdef EEZ_PLATFORM_SIMULATOR
    parameters->load_enabled = channel.simulator.load_enabled;
    parameters->load = channel.simulator.load;
    parameters->voltProgExt = channel.simulator.voltProgExt;
#endif

    parameters->flags.u_triggerMode = channel.flags.voltageTriggerMode;
    parameters->flags.i_triggerMode = channel.flags.currentTriggerMode;
    parameters->flags.triggerOutputState = channel.flags.triggerOutputState;
    parameters->flags.triggerOnListStop = channel.flags.triggerOnListStop;
    parameters->u_triggerValue = channel.u.triggerLevel;
    parameters->i_triggerValue = channel.i.triggerLevel;
    parameters->listCount = list::getListCount(channel);

    parameters->flags.currentRangeSelectionMode = channel.flags.currentRangeSelectionMode;
    parameters->flags.autoSelectCurrentRange = channel.flags.autoSelectCurrentRange;

    parameters->flags.trackingEnabled = channel.flags.trackingEnabled;

    parameters->u_rampDuration = channel.u.rampDuration;
    parameters->i_rampDuration = channel.i.rampDuration;

    parameters->outputDelayDuration = channel.outputDelayDuration;

    stringCopy(parameters->label, sizeof(parameters->label), channel.label);
    parameters->color = channel.color;
}

void GenericModule::setPowerChannelProfileParameters(int powerChannelIndex, uint8_t *buffer, bool mismatch, int recallOptions, int &numTrackingChannels) {
    auto &channel = PowerChannel::get(powerChannelIndex);
    auto parameters = (PowerChannelProfileParameters *)buffer;

    channel.flags.currentRangeSelectionMode = parameters->flags.currentRangeSelectionMode;
    channel.flags.autoSelectCurrentRange = parameters->flags.autoSelectCurrentRange;

    channel.u.set = channel.roundChannelValue(UNIT_VOLT, MIN(parameters->u_set, channel.u.max));
    channel.u.step = channel.roundChannelValue(UNIT_VOLT, parameters->u_step);
    channel.u.limit = channel.roundChannelValue(UNIT_VOLT, MIN(parameters->u_limit, channel.u.max));

    channel.i.set = channel.roundChannelValue(UNIT_AMPER, MIN(parameters->i_set, channel.i.max));
    channel.i.step = channel.roundChannelValue(UNIT_AMPER, parameters->i_step);

    channel.p_limit = channel.roundChannelValue(UNIT_WATT, MIN(parameters->p_limit, channel.u.max * channel.i.max));

    channel.prot_conf.u_delay = parameters->u_delay;
    channel.prot_conf.u_level = parameters->u_level;
    channel.prot_conf.i_delay = parameters->i_delay;
    channel.prot_conf.p_delay = parameters->p_delay;
    channel.prot_conf.p_level = parameters->p_level;

    channel.prot_conf.flags.u_state = parameters->flags.u_state;
    channel.prot_conf.flags.u_type = parameters->flags.u_type;
    channel.prot_conf.flags.i_state = parameters->flags.i_state;
    channel.prot_conf.flags.p_state = parameters->flags.p_state;

    channel.setCurrentLimit(parameters->i_limit);

#ifdef EEZ_PLATFORM_SIMULATOR
    channel.simulator.load_enabled = parameters->load_enabled;
    channel.simulator.load = parameters->load;
    channel.simulator.voltProgExt = parameters->voltProgExt;
#endif

    channel.flags.outputEnabled = 
        channel.isTripped() ||
        (!persist_conf::devConf.outputProtectionMeasureDisabled && channel.isErrorInputVoltageDetectedWhenChannellIsOff()) ||
        mismatch ||
        (recallOptions & profile::RECALL_OPTION_FORCE_DISABLE_OUTPUT) ? 
            0 : 
            parameters->flags.output_enabled;
    channel.flags.senseEnabled = parameters->flags.sense_enabled;

    if (channel.params.features & CH_FEATURE_RPROG) {
        channel.flags.rprogEnabled = parameters->flags.rprog_enabled;
    } else {
        channel.flags.rprogEnabled = 0;
    }

    channel.displayValues[0] = parameters->displayValues[0];
    channel.displayValues[1] = parameters->displayValues[1];
    channel.ytViewRate = parameters->ytViewRate;
    if (channel.displayValues[0].type == 0 && channel.displayValues[1].type == 0) {
		channel.displayValues[0].type = DISPLAY_VALUE_VOLTAGE;
		channel.displayValues[0].scale = DISPLAY_VALUE_SCALE_LIMIT;

		channel.displayValues[1].type = DISPLAY_VALUE_CURRENT;
		channel.displayValues[1].scale = DISPLAY_VALUE_SCALE_LIMIT;
	}
    if (channel.ytViewRate == 0) {
        channel.ytViewRate = GUI_YT_VIEW_RATE_DEFAULT;
    }

    channel.flags.voltageTriggerMode = (TriggerMode)parameters->flags.u_triggerMode;
    channel.flags.currentTriggerMode = (TriggerMode)parameters->flags.i_triggerMode;
    channel.flags.triggerOutputState = parameters->flags.triggerOutputState;
    channel.flags.triggerOnListStop = parameters->flags.triggerOnListStop;
    channel.u.triggerLevel = channel.roundChannelValue(UNIT_VOLT, parameters->u_triggerValue);
    channel.i.triggerLevel = channel.roundChannelValue(UNIT_AMPER, parameters->i_triggerValue);
    list::setListCount(channel, parameters->listCount);

    channel.flags.trackingEnabled = parameters->flags.trackingEnabled;
    if (channel.flags.trackingEnabled) {
        ++numTrackingChannels;
    }

    channel.u.rampDuration = parameters->u_rampDuration;
    if (channel.u.rampDuration > 0 && channel.u.rampDuration < channel.params.U_RAMP_DURATION_MIN_VALUE) {
        channel.u.rampDuration = channel.params.U_RAMP_DURATION_MIN_VALUE;
    }
    channel.i.rampDuration = parameters->i_rampDuration;

    channel.outputDelayDuration = parameters->outputDelayDuration;

    stringCopy(channel.label, sizeof(channel.label), parameters->label);
    channel.color = parameters->color;
}

bool GenericModule::writePowerChannelProfileProperties(profile::WriteContext &ctx, const uint8_t *buffer) {
    auto parameters = (const PowerChannelProfileParameters *)buffer;

    WRITE_PROPERTY("output_enabled", parameters->flags.output_enabled);
    WRITE_PROPERTY("sense_enabled", parameters->flags.sense_enabled);
    WRITE_PROPERTY("u_state", parameters->flags.u_state);
    WRITE_PROPERTY("i_state", parameters->flags.i_state);
    WRITE_PROPERTY("p_state", parameters->flags.p_state);
    WRITE_PROPERTY("rprog_enabled", parameters->flags.rprog_enabled);
	WRITE_PROPERTY("u_triggerMode", parameters->flags.u_triggerMode);
    WRITE_PROPERTY("i_triggerMode", parameters->flags.i_triggerMode);
    WRITE_PROPERTY("currentRangeSelectionMode", parameters->flags.currentRangeSelectionMode);
    WRITE_PROPERTY("autoSelectCurrentRange", parameters->flags.autoSelectCurrentRange);
    WRITE_PROPERTY("triggerOutputState", parameters->flags.triggerOutputState);
    WRITE_PROPERTY("triggerOnListStop", parameters->flags.triggerOnListStop);
    WRITE_PROPERTY("u_type", parameters->flags.u_type);
    WRITE_PROPERTY("trackingEnabled", parameters->flags.trackingEnabled);

    WRITE_PROPERTY("u_set", parameters->u_set);
    WRITE_PROPERTY("u_step", parameters->u_step);
    WRITE_PROPERTY("u_limit", parameters->u_limit);
    WRITE_PROPERTY("u_delay", parameters->u_delay);
    WRITE_PROPERTY("u_level", parameters->u_level);
    WRITE_PROPERTY("i_set", parameters->i_set);
    WRITE_PROPERTY("i_step", parameters->i_step);
    WRITE_PROPERTY("i_limit", parameters->i_limit);
    WRITE_PROPERTY("i_delay", parameters->i_delay);
    WRITE_PROPERTY("p_limit", parameters->p_limit);
    WRITE_PROPERTY("p_delay", parameters->p_delay);
    WRITE_PROPERTY("p_level", parameters->p_level);
	
	WRITE_PROPERTY("displayValue1.type", parameters->displayValues[0].type);
	WRITE_PROPERTY("displayValue1.scale", parameters->displayValues[0].scale);
	WRITE_PROPERTY("displayValue1.range", parameters->displayValues[0].range);
	
	WRITE_PROPERTY("displayValue2.type", parameters->displayValues[1].type);
	WRITE_PROPERTY("displayValue2.scale", parameters->displayValues[1].scale);
	WRITE_PROPERTY("displayValue2.range", parameters->displayValues[1].range);

	WRITE_PROPERTY("ytViewRate", parameters->ytViewRate);

	WRITE_PROPERTY("u_triggerValue", parameters->u_triggerValue);
    WRITE_PROPERTY("i_triggerValue", parameters->i_triggerValue);
    WRITE_PROPERTY("listCount", parameters->listCount);

    WRITE_PROPERTY("u_rampDuration", parameters->u_rampDuration);
    WRITE_PROPERTY("i_rampDuration", parameters->i_rampDuration);

    WRITE_PROPERTY("outputDelayDuration", parameters->outputDelayDuration);

    WRITE_PROPERTY("label", parameters->label);
    WRITE_PROPERTY("color", parameters->color);

#ifdef EEZ_PLATFORM_SIMULATOR
    WRITE_PROPERTY("load_enabled", parameters->load_enabled);
    WRITE_PROPERTY("load", parameters->load);
    WRITE_PROPERTY("voltProgExt", parameters->voltProgExt);
#endif

    return true;
}

bool GenericModule::readPowerChannelProfileProperties(profile::ReadContext &ctx, uint8_t *buffer) {
    auto parameters = (PowerChannelProfileParameters *)buffer;

    READ_FLAG("output_enabled", parameters->flags.output_enabled);
    READ_FLAG("sense_enabled", parameters->flags.sense_enabled);
    READ_FLAG("u_state", parameters->flags.u_state);
    READ_FLAG("i_state", parameters->flags.i_state);
    READ_FLAG("p_state", parameters->flags.p_state);
    READ_FLAG("rprog_enabled", parameters->flags.rprog_enabled);
    READ_FLAG("u_triggerMode", parameters->flags.u_triggerMode);
    READ_FLAG("i_triggerMode", parameters->flags.i_triggerMode);
    READ_FLAG("currentRangeSelectionMode", parameters->flags.currentRangeSelectionMode);
    READ_FLAG("autoSelectCurrentRange", parameters->flags.autoSelectCurrentRange);
    READ_FLAG("triggerOutputState", parameters->flags.triggerOutputState);
    READ_FLAG("triggerOnListStop", parameters->flags.triggerOnListStop);
    READ_FLAG("u_type", parameters->flags.u_type);
    READ_FLAG("trackingEnabled", parameters->flags.trackingEnabled);

    READ_PROPERTY("u_set", parameters->u_set);
    READ_PROPERTY("u_step", parameters->u_step);
    READ_PROPERTY("u_limit", parameters->u_limit);
    READ_PROPERTY("u_delay", parameters->u_delay);
    READ_PROPERTY("u_level", parameters->u_level);
    READ_PROPERTY("i_set", parameters->i_set);
    READ_PROPERTY("i_step", parameters->i_step);
    READ_PROPERTY("i_limit", parameters->i_limit);
    READ_PROPERTY("i_delay", parameters->i_delay);
    READ_PROPERTY("p_limit", parameters->p_limit);
    READ_PROPERTY("p_delay", parameters->p_delay);
    READ_PROPERTY("p_level", parameters->p_level);

	READ_PROPERTY("displayValue1.type", parameters->displayValues[0].type);
	READ_PROPERTY("displayValue1.scale", parameters->displayValues[0].scale);
	READ_PROPERTY("displayValue1.range", parameters->displayValues[0].range);
	
	READ_PROPERTY("displayValue2.type", parameters->displayValues[1].type);
	READ_PROPERTY("displayValue2.scale", parameters->displayValues[1].scale);
	READ_PROPERTY("displayValue2.range", parameters->displayValues[1].range);

	READ_PROPERTY("ytViewRate", parameters->ytViewRate);
	
	READ_PROPERTY("u_triggerValue", parameters->u_triggerValue);
    READ_PROPERTY("i_triggerValue", parameters->i_triggerValue);
    READ_PROPERTY("listCount", parameters->listCount);

    READ_PROPERTY("u_rampDuration", parameters->u_rampDuration);
    READ_PROPERTY("i_rampDuration", parameters->i_rampDuration);

    READ_PROPERTY("outputDelayDuration", parameters->outputDelayDuration);

    READ_STRING_PROPERTY("label", parameters->label, PowerChannel::CHANNEL_LABEL_MAX_LENGTH);
    READ_PROPERTY("color", parameters->color);

#ifdef EEZ_PLATFORM_SIMULATOR
    READ_PROPERTY("load_enabled", parameters->load_enabled);
    READ_PROPERTY("load", parameters->load);
    READ_PROPERTY("voltProgExt", parameters->voltProgExt);
#endif

    return false;
}

bool GenericModule::getProfileOutputEnable(uint8_t *buffer) {
    auto parameters = (PowerChannelProfileParameters *)buffer;
    return parameters->flags.output_enabled;
}

float GenericModule::getProfileUSet(uint8_t *buffer) {
    auto parameters = (PowerChannelProfileParameters *)buffer;
    return parameters->u_set;
}

float GenericModule::getProfileISet(uint8_t *buffer) {
    auto parameters = (PowerChannelProfileParameters *)buffer;
    return parameters->i_set;
}

bool GenericModule::testAutoRecallValuesMatch(uint8_t *bufferRecall, uint8_t *bufferDefault) {
    auto recallParameters = (PowerChannelProfileParameters *)bufferRecall;
    auto defaultParameters = (PowerChannelProfileParameters *)bufferDefault;

    return 
        recallParameters->u_set == defaultParameters->u_set &&
        recallParameters->i_set == defaultParameters->i_set;
}

eez_err_t GenericModule::getLabel(const char *&label) {
    if (!hasOnlyPowerChannels()) {
        return Module::getLabel(label);
    }
    return SCPI_ERROR_HARDWARE_MISSING;
}

eez_err_t GenericModule::setLabel(const char *label, int length) {
    if (!hasOnlyPowerChannels()) {
        return Module::setLabel(label, length);
    }
    return SCPI_ERROR_HARDWARE_MISSING;
}

eez_err_t GenericModule::getColor(uint8_t &color) {
    if (!hasOnlyPowerChannels()) {
        return Module::getColor(color);
    }
    return SCPI_ERROR_HARDWARE_MISSING;
}

eez_err_t GenericModule::setColor(uint8_t color) {
    if (!hasOnlyPowerChannels()) {
        return Module::setColor(color);
    }
    return SCPI_ERROR_HARDWARE_MISSING;
}

size_t GenericModule::getChannelLabelMaxLength(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getChannelLabelMaxLength(subchannelIndex);
    }

    return PowerChannel::CHANNEL_LABEL_MAX_LENGTH;
}

const char *GenericModule::getChannelLabel(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getChannelLabel(subchannelIndex);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    return channel->getLabel();
}

const char *GenericModule::getDefaultChannelLabel(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getDefaultChannelLabel(subchannelIndex);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    return channel->getDefaultLabel();
}

eez_err_t GenericModule::getChannelLabel(int subchannelIndex, const char *&label) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getChannelLabel(subchannelIndex, label);
    }

    label = getChannelLabel(subchannelIndex);
    return SCPI_RES_OK;
}

eez_err_t GenericModule::setChannelLabel(int subchannelIndex, const char *label, int length) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::setChannelLabel(subchannelIndex, label, length);
    }

    if (length == -1) {
        length = strlen(label);
    }
    if (length > (int)PowerChannel::CHANNEL_LABEL_MAX_LENGTH) {
        length = PowerChannel::CHANNEL_LABEL_MAX_LENGTH;
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    memcpy(channel->label, label, length);
    channel->label[length] = 0;
    return SCPI_RES_OK;
}

uint8_t GenericModule::getChannelColor(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getChannelColor(subchannelIndex);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    return channel->color;
}

eez_err_t GenericModule::getChannelColor(int subchannelIndex, uint8_t &color) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getChannelColor(subchannelIndex, color);
    }

    color = getChannelColor(subchannelIndex);
    return SCPI_RES_OK;
}

eez_err_t GenericModule::setChannelColor(int subchannelIndex, uint8_t color) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::setChannelColor(subchannelIndex, color);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    channel->color = color;
    return SCPI_RES_OK;
}

bool GenericModule::getCalibrationConfiguration(int subchannelIndex, CalibrationConfiguration &calConf, int *err) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getCalibrationConfiguration(subchannelIndex, calConf, err);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    memcpy(&calConf, &channel->cal_conf, sizeof(CalibrationConfiguration));
    return true;
}

bool GenericModule::setCalibrationConfiguration(int subchannelIndex, const CalibrationConfiguration &calConf, int *err) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::setCalibrationConfiguration(subchannelIndex, calConf, err);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    memcpy(&channel->cal_conf, &calConf, sizeof(CalibrationConfiguration));
    return true;
}

bool GenericModule::getCalibrationRemark(int subchannelIndex, const char *&calibrationRemark, int *err) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getCalibrationRemark(subchannelIndex, calibrationRemark, err);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    calibrationRemark = channel->cal_conf.calibrationRemark;
    return true;
}

bool GenericModule::getCalibrationDate(int subchannelIndex, uint32_t &calibrationDate, int *err) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getCalibrationDate(subchannelIndex, calibrationDate, err);
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    calibrationDate = channel->cal_conf.calibrationDate;
    return true;
}

int GenericModule::getNumDlogResources(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getNumDlogResources(subchannelIndex);
    }

    if (
        slotIndex == 1 && (
            channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL || 
            channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES
        )
    ) {
        return 0;
    }

    return 3;
}

DlogResourceType GenericModule::getDlogResourceType(int subchannelIndex, int resourceIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getDlogResourceType(subchannelIndex, resourceIndex);
    }

    static const DlogResourceType g_resourceTypes[] = { DLOG_RESOURCE_TYPE_U, DLOG_RESOURCE_TYPE_I, DLOG_RESOURCE_TYPE_P };
    return g_resourceTypes[resourceIndex];
}

static char g_resourceLabel[20];

const char *GenericModule::getDlogResourceLabel(int subchannelIndex, int resourceIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getDlogResourceLabel(subchannelIndex, resourceIndex);
    }

    static const char *g_resourceTypeLabels[] = { "U", "I", "P" };
    auto channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    snprintf(g_resourceLabel, sizeof(g_resourceLabel), "%s %s", channel->getLabelOrDefault(), g_resourceTypeLabels[resourceIndex]);
    return g_resourceLabel;
}

int GenericModule::getNumFunctionGeneratorResources(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getNumFunctionGeneratorResources(subchannelIndex);
    }

	auto channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});

	if (channel->powerChannelIndex == 1 && (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL || channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES)) {
		return 0;
	}

	if (channel->flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; i++) {
            if (PowerChannel::get(i).flags.trackingEnabled) {
				if (channel->powerChannelIndex > PowerChannel::get(i).powerChannelIndex) {
					return 0;
				}
				break;
            }
        }
    }
	
	return 2;
}

FunctionGeneratorResourceType GenericModule::getFunctionGeneratorResourceType(int subchannelIndex, int resourceIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getFunctionGeneratorResourceType(subchannelIndex, resourceIndex);
    }

	return resourceIndex == 0 ? FUNCTION_GENERATOR_RESOURCE_TYPE_U : FUNCTION_GENERATOR_RESOURCE_TYPE_I;
}

bool GenericModule::getFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode &triggerMode, int *err) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getFunctionGeneratorResourceTriggerMode(subchannelIndex, resourceIndex, triggerMode, err);
    }

    if (resourceIndex == 0) {
        triggerMode = getVoltageTriggerMode(subchannelIndex);
        return true;
    }

    if (resourceIndex == 1) {
        triggerMode = getCurrentTriggerMode(subchannelIndex);
        return true;
    }

    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }

    return false;
}

bool GenericModule::setFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode triggerMode, int *err) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::setFunctionGeneratorResourceTriggerMode(subchannelIndex, resourceIndex, triggerMode, err);
    }

    if (resourceIndex == 0) {
        setVoltageTriggerMode(subchannelIndex, triggerMode);
        return true;
    }

    if (resourceIndex == 1) {
        setCurrentTriggerMode(subchannelIndex, triggerMode);
        return true;
    }

    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }

    return false;
}

const char *GenericModule::getFunctionGeneratorResourceLabel(int subchannelIndex, int resourceIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::getFunctionGeneratorResourceLabel(subchannelIndex, resourceIndex);
    }

    static const char *g_resourceTypeLabels[] = { "U", "I" };
    auto channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    snprintf(g_resourceLabel, sizeof(g_resourceLabel), "%s %s", channel->getLabelOrDefault(), g_resourceTypeLabels[resourceIndex]);
    return g_resourceLabel;
}

void GenericModule::getFunctionGeneratorAmplitudeInfo(int subchannelIndex, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues) {
    if (!isPowerChannel(subchannelIndex)) {
        Module::getFunctionGeneratorAmplitudeInfo(subchannelIndex, resourceIndex, resourceType, min, max, stepValues);
        return;
    }

    auto channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (resourceIndex == 0) {
        min = getUMin(subchannelIndex);
        max = getUMax(subchannelIndex);
        if (stepValues) {
            channel->getVoltageStepValues(stepValues, false);
        }
    } else {
		min = getIMin(subchannelIndex);
		max = getIMax(subchannelIndex);
		if (stepValues) {
            channel->getCurrentStepValues(stepValues, false, true);
        }
    }
}

bool GenericModule::isMicroAmperAllowed(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::isMicroAmperAllowed(subchannelIndex);
    }

	return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isMicroAmperAllowed();
}

bool GenericModule::isAmperAllowed(int subchannelIndex) {
    if (!isPowerChannel(subchannelIndex)) {
        return Module::isAmperAllowed(subchannelIndex);
    }

	return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isAmperAllowed();
}

////////////////////////////////////////////////////////////////////////////////
// Power channel operations dispatched from psu::channel_dispatcher.
// See comment on struct Module in index.h.
////////////////////////////////////////////////////////////////////////////////

using channel_dispatcher::getCouplingType;

bool GenericModule::outputEnable(int subchannelIndex, bool enable, int *err) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (enable) {
        bool callTriggerAbort;
        if (!channel_dispatcher::testOutputEnable(channel, enable, callTriggerAbort, err)) {
            return false;
        }
    }

    outputEnableOnNextSync(subchannelIndex, enable);
    channel_dispatcher::syncOutputEnable();
    return true;
}

bool GenericModule::isTrackingAllowed(int subchannelIndex, int couplingType, int *err) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});

    if (!channel.isOk()) {
        if (err) {
            *err = SCPI_ERROR_HARDWARE_ERROR;
        }
        return false;
    }

    if (CH_NUM < 2) {
        if (err) {
            *err = SCPI_ERROR_HARDWARE_MISSING;
        }
        return false;
    }

    if (channel.powerChannelIndex < 2 && (couplingType == channel_dispatcher::COUPLING_TYPE_SERIES || couplingType == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (err) {
            *err = SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED;
        }
        return false;
    }

    return true;
}

float GenericModule::getValuePrecision(int subchannelIndex, Unit unit, float value) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.flags.trackingEnabled) {
        return channel_dispatcher::getTrackingValuePrecision(unit, value);
    }
    return channel.getValuePrecision(unit, value);
}

float GenericModule::roundChannelValue(int subchannelIndex, Unit unit, float value) {
    return roundPrec(value, getValuePrecision(subchannelIndex, unit, value));
}

float GenericModule::getUSet(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).getUSet() + PowerChannel::get(1).getUSet();
    }
    return channel.getUSet();
}

float GenericModule::getUMon(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.mon + PowerChannel::get(1).u.mon;
    }
    return channel.u.mon;
}

float GenericModule::getUMonLast(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.mon_last + PowerChannel::get(1).u.mon_last;
    }
    return channel.u.mon_last;
}

float GenericModule::getUMonDac(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.mon_dac + PowerChannel::get(1).u.mon_dac;
    }
    return channel.u.mon_dac;
}

float GenericModule::getUMonDacLast(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.mon_dac_last + PowerChannel::get(1).u.mon_dac_last;
    }
    return channel.u.mon_dac_last;
}

float GenericModule::getULimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return 2 * MIN(PowerChannel::get(0).getVoltageLimit(), PowerChannel::get(1).getVoltageLimit());
    }
    return channel.getVoltageLimit();
}

float GenericModule::getUMaxLimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return 2 * MIN(PowerChannel::get(0).getVoltageMaxLimit(), PowerChannel::get(1).getVoltageMaxLimit());
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return MIN(PowerChannel::get(0).getVoltageMaxLimit(), PowerChannel::get(1).getVoltageMaxLimit());
    } else if (channel.flags.trackingEnabled) {
        float value = channel.getVoltageMaxLimit();
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MIN(value, trackingChannel.getVoltageMaxLimit());
                }
            }
        }
        return value;
    }
    return channel.getVoltageMaxLimit();
}

float GenericModule::getUMin(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return 2 * MAX(PowerChannel::get(0).u.min, PowerChannel::get(1).u.min);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return MAX(PowerChannel::get(0).u.min, PowerChannel::get(1).u.min);
    } else if (channel.flags.trackingEnabled) {
        float value = channel.u.min;
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MAX(value, trackingChannel.u.min);
                }
            }
        }
        return value;
    }
    return channel.u.min;
}

float GenericModule::getUDef(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.def + PowerChannel::get(1).u.def;
    }
    return channel.u.def;
}

float GenericModule::getUMax(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return 2 * MIN(PowerChannel::get(0).u.max, PowerChannel::get(1).u.max);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return MIN(PowerChannel::get(0).u.max, PowerChannel::get(1).u.max);
    } else if (channel.flags.trackingEnabled) {
        float value = channel.u.max;
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MIN(value, trackingChannel.u.max);
                }
            }
        }
        return value;
    }
    return channel.u.max;
}

float GenericModule::getUMaxOvpLimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.flags.rprogEnabled) {
        return getUMax(subchannelIndex) + 0.05f;
    }
    return getUMax(subchannelIndex);
}

float GenericModule::getUMaxOvpLevel(int subchannelIndex) {
    return getUMax(subchannelIndex) + 0.05f;
}

float GenericModule::getUProtectionLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).prot_conf.u_level + PowerChannel::get(1).prot_conf.u_level + 0.01f;
    }
    return channel.prot_conf.u_level;
}

void GenericModule::setVoltageEx(int subchannelIndex, float voltage) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        PowerChannel::get(0).setVoltage(voltage / 2);
        PowerChannel::get(1).setVoltage(voltage / 2);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        PowerChannel::get(0).setVoltage(voltage);
        PowerChannel::get(1).setVoltage(voltage);
    } else if (channel.flags.trackingEnabled) {
        voltage = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, voltage);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setVoltage(voltage);
            }
        }
    } else {
        channel.setVoltage(voltage);
    }
}

void GenericModule::setVoltageStep(int subchannelIndex, float voltageStep) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).u.step = voltageStep;
        PowerChannel::get(1).u.step = voltageStep;
    } else if (channel.flags.trackingEnabled) {
        voltageStep = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, voltageStep);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.u.step = voltageStep;
            }
        }
    } else {
        channel.u.step = voltageStep;
    }
}

void GenericModule::setVoltageLimit(int subchannelIndex, float limit) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        PowerChannel::get(0).setVoltageLimit(limit / 2);
        PowerChannel::get(1).setVoltageLimit(limit / 2);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        PowerChannel::get(0).setVoltageLimit(limit);
        PowerChannel::get(1).setVoltageLimit(limit);
    } else if (channel.flags.trackingEnabled) {
        limit = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, limit);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setVoltageLimit(limit);
            }
        }
    } else {
        channel.setVoltageLimit(limit);
    }
}

void GenericModule::setOvpParameters(int subchannelIndex, int state, int type, float level, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});

    if (!state && isOvpTripped(subchannelIndex)) {
        clearOvpProtection(subchannelIndex);
    }

    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        float coupledLevel = getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES ? level / 2 : level;

        coupledLevel = roundPrec(coupledLevel, PowerChannel::get(0).getVoltageResolution());

        PowerChannel::get(0).prot_conf.flags.u_state = state;
        if (PowerChannel::get(0).params.features & CH_FEATURE_HW_OVP) {
            PowerChannel::get(0).prot_conf.flags.u_type = type;
        }
        PowerChannel::get(0).prot_conf.u_level = coupledLevel;
        PowerChannel::get(0).prot_conf.u_delay = delay;

        PowerChannel::get(1).prot_conf.flags.u_state = state;
        if (PowerChannel::get(1).params.features & CH_FEATURE_HW_OVP) {
            PowerChannel::get(1).prot_conf.flags.u_type = type;
        }
        PowerChannel::get(1).prot_conf.u_level = coupledLevel;
        PowerChannel::get(1).prot_conf.u_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        level = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, level);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.u_state = state;
                if (trackingChannel.params.features & CH_FEATURE_HW_OVP) {
                    trackingChannel.prot_conf.flags.u_type = type;
                }
                trackingChannel.prot_conf.u_level = level;
                trackingChannel.prot_conf.u_delay = delay;
            }
        }
    } else {
        channel.prot_conf.flags.u_state = state;
        if (channel.params.features & CH_FEATURE_HW_OVP) {
            channel.prot_conf.flags.u_type = type;
        }
        channel.prot_conf.u_level = roundPrec(level, channel.getVoltageResolution());
        channel.prot_conf.u_delay = delay;
    }
}

void GenericModule::setOvpState(int subchannelIndex, int state) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.flags.u_state = state;
        PowerChannel::get(1).prot_conf.flags.u_state = state;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.u_state = state;
            }
        }
    } else {
        channel.prot_conf.flags.u_state = state;
    }
}

void GenericModule::setOvpType(int subchannelIndex, int type) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (PowerChannel::get(0).params.features & CH_FEATURE_HW_OVP) {
            PowerChannel::get(0).prot_conf.flags.u_type = type;
        }
        if (PowerChannel::get(1).params.features & CH_FEATURE_HW_OVP) {
            PowerChannel::get(1).prot_conf.flags.u_type = type;
        }
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.params.features & CH_FEATURE_HW_OVP) {
                if (trackingChannel.flags.trackingEnabled) {
                    trackingChannel.prot_conf.flags.u_type = type;
                }
            }
        }
    } else {
        if (channel.params.features & CH_FEATURE_HW_OVP) {
            channel.prot_conf.flags.u_type = type;
        }
    }
}

void GenericModule::setOvpLevel(int subchannelIndex, float level) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        float coupledLevel = getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES ? level / 2 : level;
        coupledLevel = roundPrec(coupledLevel, PowerChannel::get(0).getVoltageResolution());
        PowerChannel::get(0).prot_conf.u_level = coupledLevel;
        PowerChannel::get(1).prot_conf.u_level = coupledLevel;
    } else if (channel.flags.trackingEnabled) {
        level = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, level);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.u_level = level;
            }
        }
    } else {
        channel.prot_conf.u_level = roundPrec(level, channel.getVoltageResolution());
    }
}

void GenericModule::setOvpDelay(int subchannelIndex, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.u_delay = delay;
        PowerChannel::get(1).prot_conf.u_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.u_delay = delay;
            }
        }
    } else {
        channel.prot_conf.u_delay = delay;
    }
}

////////////////////////////////////////////////////////////////////////////////

float GenericModule::getISet(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).getISet() + PowerChannel::get(1).getISet();
    }
    return channel.getISet();
}

float GenericModule::getIMon(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).i.mon + PowerChannel::get(1).i.mon;
    }
    return channel.i.mon;
}

float GenericModule::getIMonLast(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).i.mon_last + PowerChannel::get(1).i.mon_last;
    }
    return channel.i.mon_last;
}

float GenericModule::getIMonDac(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).i.mon_dac + PowerChannel::get(1).i.mon_dac;
    }
    return channel.i.mon_dac;
}

float GenericModule::getILimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return 2 * MIN(PowerChannel::get(0).getCurrentLimit(), PowerChannel::get(1).getCurrentLimit());
    }
    return channel.getCurrentLimit();
}

float GenericModule::getIMaxLimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return 2 * MIN(PowerChannel::get(0).getMaxCurrentLimit(), PowerChannel::get(1).getMaxCurrentLimit());
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return MIN(PowerChannel::get(0).getMaxCurrentLimit(), PowerChannel::get(1).getMaxCurrentLimit());
    } else if (channel.flags.trackingEnabled) {
        float value = channel.getMaxCurrentLimit();
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MIN(value, trackingChannel.getMaxCurrentLimit());
                }
            }
        }
        return value;
    }
    return channel.getMaxCurrentLimit();
}

float GenericModule::getIMin(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return 2 * MAX(PowerChannel::get(0).i.min, PowerChannel::get(1).i.min);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return MAX(PowerChannel::get(0).i.min, PowerChannel::get(1).i.min);
    } else if (channel.flags.trackingEnabled) {
        float value = channel.i.min;
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MAX(value, trackingChannel.i.min);
                }
            }
        }
        return value;
    }
    return channel.i.min;
}

float GenericModule::getIDef(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).i.def + PowerChannel::get(1).i.def;
    }
    return channel.i.def;
}

float GenericModule::getIMax(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return 2 * MIN(PowerChannel::get(0).i.max, PowerChannel::get(1).i.max);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return MIN(PowerChannel::get(0).i.max, PowerChannel::get(1).i.max);
    } else if (channel.flags.trackingEnabled) {
        float value = channel.i.max;
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MIN(value, trackingChannel.i.max);
                }
            }
        }
        return value;
    }
    return channel.i.max;
}

void GenericModule::setCurrentEx(int subchannelIndex, float current) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        PowerChannel::get(0).setCurrent(current / 2);
        PowerChannel::get(1).setCurrent(current / 2);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        PowerChannel::get(0).setCurrent(current);
        PowerChannel::get(1).setCurrent(current);
    } else if (channel.flags.trackingEnabled) {
        current = channel_dispatcher::roundTrackingValuePrecision(UNIT_AMPER, current);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setCurrent(current);
            }
        }
    } else {
        channel.setCurrent(current);
    }
}

void GenericModule::setCurrentStep(int subchannelIndex, float currentStep) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).i.step = currentStep;
        PowerChannel::get(1).i.step = currentStep;
    } else if (channel.flags.trackingEnabled) {
        currentStep = channel_dispatcher::roundTrackingValuePrecision(UNIT_AMPER, currentStep);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.i.step = currentStep;
            }
        }
    } else {
        channel.i.step = currentStep;
    }
}

void GenericModule::setCurrentLimit(int subchannelIndex, float limit) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        PowerChannel::get(0).setCurrentLimit(limit / 2);
        PowerChannel::get(1).setCurrentLimit(limit / 2);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        PowerChannel::get(0).setCurrentLimit(limit);
        PowerChannel::get(1).setCurrentLimit(limit);
    } else if (channel.flags.trackingEnabled) {
        limit = channel_dispatcher::roundTrackingValuePrecision(UNIT_AMPER, limit);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setCurrentLimit(limit);
            }
        }
    } else {
        channel.setCurrentLimit(limit);
    }
}

void GenericModule::setOcpParameters(int subchannelIndex, int state, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});

    if (!state && isOcpTripped(subchannelIndex)) {
        clearOcpProtection(subchannelIndex);
    }

    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.flags.i_state = state;
        PowerChannel::get(0).prot_conf.i_delay = delay;

        PowerChannel::get(1).prot_conf.flags.i_state = state;
        PowerChannel::get(1).prot_conf.i_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.i_state = state;
                trackingChannel.prot_conf.i_delay = delay;
            }
        }
    } else {
        channel.prot_conf.flags.i_state = state;
        channel.prot_conf.i_delay = delay;
    }
}

void GenericModule::setOcpState(int subchannelIndex, int state) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.flags.i_state = state;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.i_state = state;
            }
        }
    } else {
        channel.prot_conf.flags.i_state = state;
    }
}

void GenericModule::setOcpDelay(int subchannelIndex, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.i_delay = delay;
        PowerChannel::get(1).prot_conf.i_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.i_delay = delay;
            }
        }
    } else {
        channel.prot_conf.i_delay = delay;
    }
}

////////////////////////////////////////////////////////////////////////////////

float GenericModule::getPowerLimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return 2 * MIN(PowerChannel::get(0).getPowerLimit(), PowerChannel::get(1).getPowerLimit());
    }
    return channel.getPowerLimit();
}

float GenericModule::getPowerMaxLimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return 2 * MIN(PowerChannel::get(0).params.PTOT, PowerChannel::get(1).params.PTOT);
    }
    return channel.params.PTOT;
}

float GenericModule::getPowerDefaultLimit(int subchannelIndex) {
    return getPowerMaxLimit(subchannelIndex);
}

float GenericModule::getPowerProtectionLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).prot_conf.p_level + PowerChannel::get(1).prot_conf.p_level;
    }
    return channel.prot_conf.p_level;
}

void GenericModule::setPowerLimit(int subchannelIndex, float limit) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setPowerLimit(limit / 2);
        PowerChannel::get(1).setPowerLimit(limit / 2);
    } else if (channel.flags.trackingEnabled) {
        limit = channel_dispatcher::roundTrackingValuePrecision(UNIT_WATT, limit);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setPowerLimit(limit);
            }
        }
    } else {
        channel.setPowerLimit(limit);
    }

    if (getOppLevel(subchannelIndex) > getPowerLimit(subchannelIndex)) {
        setOppLevel(subchannelIndex, getPowerLimit(subchannelIndex));
    }
}

float GenericModule::getOppLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).prot_conf.p_level + PowerChannel::get(1).prot_conf.p_level;
    }
    return channel.prot_conf.p_level;
}

float GenericModule::getOppMinLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return 2 * MAX(PowerChannel::get(0).params.OPP_MIN_LEVEL, PowerChannel::get(1).params.OPP_MIN_LEVEL);
    }
    return channel.params.OPP_MIN_LEVEL;
}

float GenericModule::getOppMaxLevel(int subchannelIndex) {
    return getPowerLimit(subchannelIndex);
}

float GenericModule::getOppDefaultLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).params.OPP_DEFAULT_LEVEL + PowerChannel::get(1).params.OPP_DEFAULT_LEVEL;
    }
    return channel.params.OPP_DEFAULT_LEVEL;
}

void GenericModule::setOppParameters(int subchannelIndex, int state, float level, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});

    if (!state && isOppTripped(subchannelIndex)) {
        clearOppProtection(subchannelIndex);
    }

    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        float coupledLevel = level / 2;

        coupledLevel = roundPrec(coupledLevel, PowerChannel::get(0).getPowerResolution());

        PowerChannel::get(0).prot_conf.flags.p_state = state;
        PowerChannel::get(0).prot_conf.p_level = coupledLevel;
        PowerChannel::get(0).prot_conf.p_delay = delay;

        PowerChannel::get(1).prot_conf.flags.p_state = state;
        PowerChannel::get(1).prot_conf.p_level = coupledLevel;
        PowerChannel::get(1).prot_conf.p_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        level = channel_dispatcher::roundTrackingValuePrecision(UNIT_WATT, level);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.p_state = state;
                trackingChannel.prot_conf.p_level = level;
                trackingChannel.prot_conf.p_delay = delay;
            }
        }
    } else {
        channel.prot_conf.flags.p_state = state;
        channel.prot_conf.p_level = roundPrec(level, channel.getPowerResolution());
        channel.prot_conf.p_delay = delay;
    }
}

void GenericModule::setOppState(int subchannelIndex, int state) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.flags.p_state = state;
        PowerChannel::get(1).prot_conf.flags.p_state = state;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.p_state = state;
            }
        }
    } else {
        channel.prot_conf.flags.p_state = state;
    }
}

void GenericModule::setOppLevel(int subchannelIndex, float level) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        float coupledLevel = level / 2;

        coupledLevel = roundPrec(coupledLevel, PowerChannel::get(0).getPowerResolution());

        PowerChannel::get(0).prot_conf.p_level = coupledLevel;
        PowerChannel::get(1).prot_conf.p_level = coupledLevel;
    } else if (channel.flags.trackingEnabled) {
        level = channel_dispatcher::roundTrackingValuePrecision(UNIT_WATT, level);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.p_level = level;
            }
        }
    } else {
        channel.prot_conf.p_level = roundPrec(level, channel.getPowerResolution());
    }
}

void GenericModule::setOppDelay(int subchannelIndex, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.p_delay = delay;
        PowerChannel::get(1).prot_conf.p_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.p_delay = delay;
            }
        }
    } else {
        channel.prot_conf.p_delay = delay;
    }
}

void GenericModule::setVoltageRampDuration(int subchannelIndex, float duration) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    duration = roundPrec(duration, RAMP_DURATION_PREC);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).u.rampDuration = duration;
        PowerChannel::get(1).u.rampDuration = duration;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.u.rampDuration = duration;
            }
        }
    } else {
        channel.u.rampDuration = duration;
    }
}

void GenericModule::setCurrentRampDuration(int subchannelIndex, float duration) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    duration = roundPrec(duration, RAMP_DURATION_PREC);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).i.rampDuration = duration;
        PowerChannel::get(1).i.rampDuration = duration;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.i.rampDuration = duration;
            }
        }
    } else {
        channel.i.rampDuration = duration;
    }
}

void GenericModule::setOutputDelayDuration(int subchannelIndex, float duration) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    duration = roundPrec(duration, RAMP_DURATION_PREC);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).outputDelayDuration = duration;
        PowerChannel::get(1).outputDelayDuration = duration;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.outputDelayDuration = duration;
            }
        }
    } else {
        channel.outputDelayDuration = duration;
    }
}

void GenericModule::outputEnableOnNextSync(int subchannelIndex, bool enable) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).flags.doOutputEnableOnNextSync = 1;
        PowerChannel::get(0).flags.outputEnabledValueOnNextSync = enable;

        PowerChannel::get(1).flags.doOutputEnableOnNextSync = 1;
        PowerChannel::get(1).flags.outputEnabledValueOnNextSync = enable;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.flags.doOutputEnableOnNextSync = 1;
                trackingChannel.flags.outputEnabledValueOnNextSync = enable;
            }
        }
    } else {
        channel.flags.doOutputEnableOnNextSync = 1;
        channel.flags.outputEnabledValueOnNextSync = enable;
    }
}

void GenericModule::calibrationEnable(int subchannelIndex, bool enable) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->calibrationEnable(enable);
}

void GenericModule::remoteSensingEnable(int subchannelIndex, bool enable) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).remoteSensingEnable(enable);
        PowerChannel::get(1).remoteSensingEnable(enable);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.remoteSensingEnable(enable);
            }
        }
    } else {
        channel.remoteSensingEnable(enable);
    }
}

////////////////////////////////////////////////////////////////////////////////

bool GenericModule::isTripped(int subchannelIndex, int &powerChannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (PowerChannel::get(0).isTripped()) {
            powerChannelIndex = 0;
            return true;
        }
        powerChannelIndex = 1;
        return PowerChannel::get(1).isTripped();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.isTripped()) {
                powerChannelIndex = i;
                return true;
            }
        }
        return false;
    } else {
        if (channel.isTripped()) {
            powerChannelIndex = channel.powerChannelIndex;
            return true;
        }

        bool triggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(channel.channelAddress) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(channel.channelAddress) != TRIGGER_MODE_FIXED;
        if (triggerModeEnabled) {
            for (int i = 0; i < CH_NUM; ++i) {
                if (i != channel.powerChannelIndex) {
                    PowerChannel &otherChannel = PowerChannel::get(i);
                    bool otherTriggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(otherChannel.channelAddress) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(otherChannel.channelAddress) != TRIGGER_MODE_FIXED;
                    if (otherTriggerModeEnabled && otherChannel.isTripped()) {
                        powerChannelIndex = i;
                        return true;
                    }
                }
            }
        }
        return false;
    }
}

bool GenericModule::isSignificantInputVoltageDetectedWhenChannellIsOff(int subchannelIndex, int &powerChannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (PowerChannel::get(0).isSignificantInputVoltageDetectedWhenChannellIsOff()) {
            powerChannelIndex = 0;
            return true;
        }
        powerChannelIndex = 1;
        return PowerChannel::get(1).isSignificantInputVoltageDetectedWhenChannellIsOff();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.isSignificantInputVoltageDetectedWhenChannellIsOff()) {
                powerChannelIndex = i;
                return true;
            }
        }
        return false;
    } else {
        if (channel.isSignificantInputVoltageDetectedWhenChannellIsOff()) {
            powerChannelIndex = channel.powerChannelIndex;
            return true;
        }

        bool triggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(channel.channelAddress) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(channel.channelAddress) != TRIGGER_MODE_FIXED;
        if (triggerModeEnabled) {
            for (int i = 0; i < CH_NUM; ++i) {
                if (i != channel.powerChannelIndex) {
                    PowerChannel &otherChannel = PowerChannel::get(i);
                    bool otherTriggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(otherChannel.channelAddress) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(otherChannel.channelAddress) != TRIGGER_MODE_FIXED;
                    if (otherTriggerModeEnabled && otherChannel.isSignificantInputVoltageDetectedWhenChannellIsOff()) {
                        powerChannelIndex = i;
                        return true;
                    }
                }
            }
        }
        return false;
    }    
}

bool GenericModule::isErrorInputVoltageDetectedWhenChannellIsOff(int subchannelIndex, int &powerChannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (PowerChannel::get(0).isErrorInputVoltageDetectedWhenChannellIsOff()) {
            powerChannelIndex = 0;
            return true;
        }
        powerChannelIndex = 1;
        return PowerChannel::get(1).isErrorInputVoltageDetectedWhenChannellIsOff();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.isErrorInputVoltageDetectedWhenChannellIsOff()) {
                powerChannelIndex = i;
                return true;
            }
        }
        return false;
    } else {
        if (channel.isErrorInputVoltageDetectedWhenChannellIsOff()) {
            powerChannelIndex = channel.powerChannelIndex;
            return true;
        }

        bool triggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(channel.channelAddress) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(channel.channelAddress) != TRIGGER_MODE_FIXED;
        if (triggerModeEnabled) {
            for (int i = 0; i < CH_NUM; ++i) {
                if (i != channel.powerChannelIndex) {
                    PowerChannel &otherChannel = PowerChannel::get(i);
                    bool otherTriggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(otherChannel.channelAddress) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(otherChannel.channelAddress) != TRIGGER_MODE_FIXED;
                    if (otherTriggerModeEnabled && otherChannel.isErrorInputVoltageDetectedWhenChannellIsOff()) {
                        powerChannelIndex = i;
                        return true;
                    }
                }
            }
        }
        return false;
    }
}

void GenericModule::clearProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearProtection();
        PowerChannel::get(1).clearProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearProtection();
            }
        }
    } else {
        channel.clearProtection();
    }
}

void GenericModule::clearOvpProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearOvpProtection();
        PowerChannel::get(1).clearOvpProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearOvpProtection();
            }
        }
    } else {
        channel.clearOvpProtection();
    }
}

void GenericModule::clearOcpProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearOcpProtection();
        PowerChannel::get(1).clearOcpProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearOcpProtection();
            }
        }
    } else {
        channel.clearOcpProtection();
    }
}

void GenericModule::clearOppProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearOppProtection();
        PowerChannel::get(1).clearOppProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearOppProtection();
            }
        }
    } else {
        channel.clearOppProtection();
    }
}

void GenericModule::clearOtpProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearOtpProtection();
        PowerChannel::get(1).clearOtpProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearOtpProtection();
            }
        }
    } else {
        channel.clearOtpProtection();
    }
}

void GenericModule::disableProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).disableProtection();
        PowerChannel::get(1).disableProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.disableProtection();
            }
        }
    } else {
        channel.disableProtection();
    }
}

bool GenericModule::isOvpTripped(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).ovp.flags.tripped || PowerChannel::get(1).ovp.flags.tripped;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.ovp.flags.tripped) {
                return true;
            }
        }
        return false;
    } else {
        return channel.ovp.flags.tripped;
    }
}

bool GenericModule::isOcpTripped(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).ocp.flags.tripped || PowerChannel::get(1).ocp.flags.tripped;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.ocp.flags.tripped) {
                return true;
            }
        }
        return false;
    } else {
        return channel.ocp.flags.tripped;
    }
}

bool GenericModule::isOppTripped(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).opp.flags.tripped || PowerChannel::get(1).opp.flags.tripped;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.opp.flags.tripped) {
                return true;
            }
        }
        return false;
    } else {
        return channel.opp.flags.tripped;
    }
}

bool GenericModule::isOtpTripped(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return temperature::sensors[temp_sensor::CH1].isTripped() || temperature::sensors[temp_sensor::CH2].isTripped();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && temperature::sensors[temp_sensor::CH1 + i].isTripped()) {
                return true;
            }
        }
        return false;
    } else {
        return temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].isTripped();
    }
}

void GenericModule::setOtpParameters(int subchannelIndex, int state, float level, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});

    if (!state && isOtpTripped(subchannelIndex)) {
        clearOtpProtection(subchannelIndex);
    }

    delay = roundPrec(delay, 0.001f);
    level = roundPrec(level, 1);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        temperature::sensors[temp_sensor::CH1].prot_conf.state = state ? true : false;
        temperature::sensors[temp_sensor::CH1].prot_conf.level = level;
        temperature::sensors[temp_sensor::CH1].prot_conf.delay = delay;

        temperature::sensors[temp_sensor::CH2].prot_conf.state = state ? true : false;
        temperature::sensors[temp_sensor::CH2].prot_conf.level = level;
        temperature::sensors[temp_sensor::CH2].prot_conf.delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                temperature::sensors[temp_sensor::CH1 + i].prot_conf.state = state ? true : false;
                temperature::sensors[temp_sensor::CH1 + i].prot_conf.level = level;
                temperature::sensors[temp_sensor::CH1 + i].prot_conf.delay = delay;
            }
        }
    } else {
        temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].prot_conf.state = state ? true : false;
        temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].prot_conf.level = level;
        temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].prot_conf.delay = delay;
    }
}

////////////////////////////////////////////////////////////////////////////////

void GenericModule::setDisplayViewSettings(int subchannelIndex, void *displayValuesArg, float ytViewRate) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    DisplayValue *displayValues = (DisplayValue *)displayValuesArg;

    bool resetHistory = false;

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).displayValues[0] = displayValues[0];
        PowerChannel::get(0).displayValues[1] = displayValues[1];
        if (PowerChannel::get(0).ytViewRate != ytViewRate) {
            PowerChannel::get(0).ytViewRate = ytViewRate;
            resetHistory = true;
        }

        PowerChannel::get(1).displayValues[0] = displayValues[0];
        PowerChannel::get(1).displayValues[1] = displayValues[1];
        if (PowerChannel::get(1).ytViewRate != ytViewRate) {
            PowerChannel::get(1).ytViewRate = ytViewRate;
            resetHistory = true;
        }
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.displayValues[1] = displayValues[0];
                trackingChannel.displayValues[1] = displayValues[1];
                if (trackingChannel.ytViewRate != ytViewRate) {
                    trackingChannel.ytViewRate = ytViewRate;
                    resetHistory = true;
                }
            }
        }
    } else {
        channel.displayValues[0] = displayValues[0];
        channel.displayValues[1] = displayValues[1];
        if (channel.ytViewRate != ytViewRate) {
            channel.ytViewRate = ytViewRate;
            resetHistory = true;
        }
    }

    if (resetHistory) {
        if (!isPsuThread()) {
            sendMessageToPsu(PSU_MESSAGE_RESET_CHANNELS_HISTORY);
        } else {
            PowerChannel::resetHistoryForAllChannels();
        }
    }
}

TriggerMode GenericModule::getVoltageTriggerMode(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).getVoltageTriggerMode();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.getVoltageTriggerMode();
            }
        }
    }

    return channel.getVoltageTriggerMode();
}

void GenericModule::setVoltageTriggerMode(int subchannelIndex, TriggerMode mode) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setVoltageTriggerMode(mode);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setVoltageTriggerMode(mode);
            }
        }
    } else {
        channel.setVoltageTriggerMode(mode);
    }
}

TriggerMode GenericModule::getCurrentTriggerMode(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).getCurrentTriggerMode();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.getCurrentTriggerMode();
            }
        }
    }
    return channel.getCurrentTriggerMode();
}

void GenericModule::setCurrentTriggerMode(int subchannelIndex, TriggerMode mode) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setCurrentTriggerMode(mode);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setCurrentTriggerMode(mode);
            }
        }
    } else {
        channel.setCurrentTriggerMode(mode);
    }
}

bool GenericModule::getTriggerOutputState(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).getTriggerOutputState();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.getTriggerOutputState();
            }
        }
    }
    return channel.getTriggerOutputState();
}

void GenericModule::setTriggerOutputState(int subchannelIndex, bool enable) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setTriggerOutputState(enable);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setTriggerOutputState(enable);
            }
        }
    } else {
        channel.setTriggerOutputState(enable);
    }
}

int GenericModule::getTriggerOnListStop(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).getTriggerOnListStop();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.getTriggerOnListStop();
            }
        }
    }
    return channel.getTriggerOnListStop();
}

void GenericModule::setTriggerOnListStop(int subchannelIndex, int valueArg) {
    TriggerOnListStop value = (TriggerOnListStop)valueArg;
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setTriggerOnListStop(value);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setTriggerOnListStop(value);
            }
        }
    } else {
        channel.setTriggerOnListStop(value);
    }
}

float GenericModule::getTriggerVoltage(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).u.triggerLevel;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.u.triggerLevel;
            }
        }
    }
    return channel.u.triggerLevel;
}

void GenericModule::setTriggerVoltage(int subchannelIndex, float value) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    value = roundChannelValue(subchannelIndex, UNIT_VOLT, value);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).u.triggerLevel = value;
    } else if (channel.flags.trackingEnabled) {
        value = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, value);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.u.triggerLevel = value;
            }
        }
    } else {
        channel.u.triggerLevel = value;
    }
}

float GenericModule::getTriggerCurrent(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).i.triggerLevel;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.i.triggerLevel;
            }
        }
    }
    return channel.i.triggerLevel;
}

void GenericModule::setTriggerCurrent(int subchannelIndex, float value) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    value = roundChannelValue(subchannelIndex, UNIT_AMPER, value);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).i.triggerLevel = value;
    } else if (channel.flags.trackingEnabled) {
        value = channel_dispatcher::roundTrackingValuePrecision(UNIT_AMPER, value);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.i.triggerLevel = value;
            }
        }
    } else {
        channel.i.triggerLevel = value;
    }
}

void GenericModule::setDwellList(int subchannelIndex, float *list, uint16_t listLength) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        list::setDwellList(PowerChannel::get(0), list, listLength);
        list::setDwellList(PowerChannel::get(1), list, listLength);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                list::setDwellList(trackingChannel, list, listLength);
            }
        }
    } else {
        list::setDwellList(channel, list, listLength);
    }
}

void GenericModule::setVoltageList(int subchannelIndex, float *list, uint16_t listLength) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        list::setVoltageList(PowerChannel::get(0), list, listLength);
        list::setVoltageList(PowerChannel::get(1), list, listLength);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                list::setVoltageList(trackingChannel, list, listLength);
            }
        }
    } else {
        list::setVoltageList(channel, list, listLength);
    }
}

void GenericModule::setCurrentList(int subchannelIndex, float *list, uint16_t listLength) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        list::setCurrentList(PowerChannel::get(0), list, listLength);
        list::setCurrentList(PowerChannel::get(1), list, listLength);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                list::setCurrentList(trackingChannel, list, listLength);
            }
        }
    } else {
        list::setCurrentList(channel, list, listLength);
    }
}

void GenericModule::setListCount(int subchannelIndex, uint16_t value) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        list::setListCount(PowerChannel::get(0), value);
        list::setListCount(PowerChannel::get(1), value);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                list::setListCount(trackingChannel, value);
            }
        }
    } else {
        list::setListCount(channel, value);
    }
}

void GenericModule::setCurrentRangeSelectionMode(int subchannelIndex, int modeArg) {
    CurrentRangeSelectionMode mode = (CurrentRangeSelectionMode)modeArg;
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setCurrentRangeSelectionMode(mode);
        PowerChannel::get(1).setCurrentRangeSelectionMode(mode);
    } else {
        channel.setCurrentRangeSelectionMode(mode);
    }
}

void GenericModule::enableAutoSelectCurrentRange(int subchannelIndex, bool enable) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).enableAutoSelectCurrentRange(enable);
        PowerChannel::get(1).enableAutoSelectCurrentRange(enable);
    } else {
        channel.enableAutoSelectCurrentRange(enable);
    }
}

int GenericModule::getPowerChannelIndex(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->powerChannelIndex;
}

const void *GenericModule::getChannelParams(int subchannelIndex) {
    return &PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->params;
}

float GenericModule::getUMonAdc(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->u.mon_adc;
}

float GenericModule::getIMonAdc(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->i.mon_adc;
}

bool GenericModule::isOutputEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isOutputEnabled();
}

void GenericModule::remoteProgrammingEnable(int subchannelIndex, bool enable) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->remoteProgrammingEnable(enable);
}

bool GenericModule::isRemoteProgrammingEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isRemoteProgrammingEnabled();
}

bool GenericModule::isRemoteSensingEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isRemoteSensingEnabled();
}

bool GenericModule::isCalibrationEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isCalibrationEnabled();
}

bool GenericModule::isCalibrationExists(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isCalibrationExists();
}

bool GenericModule::isVoltageCalibrationExists(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isVoltageCalibrationExists();
}

bool GenericModule::isCurrentCalibrationExists(int subchannelIndex, uint8_t currentRange) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isCurrentCalibrationExists(currentRange);
}

bool GenericModule::isTrackingEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->flags.trackingEnabled;
}

bool GenericModule::isTestFailed(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isTestFailed();
}

bool GenericModule::isChannelOk(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isOk();
}

bool GenericModule::isChannelTripped(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isTripped();
}

bool GenericModule::isPowerOk(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->flags.powerOk;
}

bool GenericModule::hasSupportForCurrentDualRange(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->hasSupportForCurrentDualRange();
}

bool GenericModule::isAutoSelectCurrentRangeEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isAutoSelectCurrentRangeEnabled();
}

int GenericModule::getCurrentRangeSelectionMode(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getCurrentRangeSelectionMode();
}

uint8_t GenericModule::getCurrentCurrentRange(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->flags.currentCurrentRange;
}

float GenericModule::getDualRangeMax(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getDualRangeMax();
}

void GenericModule::setCurrentRange(int subchannelIndex, uint8_t currentRange) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->setCurrentRange(currentRange);
}

bool GenericModule::isVoltageWithinRange(int subchannelIndex, float u) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isVoltageWithinRange(u);
}

bool GenericModule::isVoltageLimitExceeded(int subchannelIndex, float u) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isVoltageLimitExceeded(u);
}

bool GenericModule::isCurrentWithinRange(int subchannelIndex, float i) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isCurrentWithinRange(i);
}

bool GenericModule::isCurrentLimitExceeded(int subchannelIndex, float i) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isCurrentLimitExceeded(i);
}

bool GenericModule::isPowerLimitExceeded(int subchannelIndex, float u, float i, int *err) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isPowerLimitExceeded(u, i, err);
}

bool GenericModule::isMaxCurrentLimited(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->isMaxCurrentLimited();
}

int GenericModule::getMaxCurrentLimitCause(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getMaxCurrentLimitCause();
}

const void *GenericModule::getUValue(int subchannelIndex) {
    return &PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->u;
}

const void *GenericModule::getIValue(int subchannelIndex) {
    return &PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->i;
}

float GenericModule::getCurrentLimit(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getCurrentLimit();
}

float GenericModule::getVoltageStep(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->u.step;
}

float GenericModule::getCurrentStep(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->i.step;
}

void GenericModule::setVoltageStepRaw(int subchannelIndex, float step) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->u.step = step;
}

void GenericModule::setCurrentStepRaw(int subchannelIndex, float step) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->i.step = step;
}

float GenericModule::getVoltageRampDuration(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->u.rampDuration;
}

float GenericModule::getCurrentRampDuration(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->i.rampDuration;
}

float GenericModule::getOutputDelayDuration(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->outputDelayDuration;
}

int GenericModule::getMode(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getMode();
}

const char *GenericModule::getModeStr(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getModeStr();
}

int GenericModule::getAdvancedOptionsPageId(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getAdvancedOptionsPageId();
}

int GenericModule::getOvpState(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->prot_conf.flags.u_state;
}

int GenericModule::getOvpType(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->prot_conf.flags.u_type;
}

float GenericModule::getOvpDelay(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->prot_conf.u_delay;
}

int GenericModule::getOcpState(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->prot_conf.flags.i_state;
}

float GenericModule::getOcpDelay(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->prot_conf.i_delay;
}

int GenericModule::getOppState(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->prot_conf.flags.p_state;
}

float GenericModule::getOppDelay(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->prot_conf.p_delay;
}

void GenericModule::getDisplayValues(int subchannelIndex, void *outDisplayValues) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    DisplayValue *out = (DisplayValue *)outDisplayValues;
    out[0] = channel->displayValues[0];
    out[1] = channel->displayValues[1];
}

float GenericModule::getDisplayValueRange(int subchannelIndex, int displayValueIndex) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    return channel->displayValues[displayValueIndex].getRange(channel);
}

float GenericModule::getDisplayValueMaxRange(int subchannelIndex, int displayValueIndex) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex});
    return channel->displayValues[displayValueIndex].getMaxRange(channel);
}

float GenericModule::getYtViewRate(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->ytViewRate;
}

void GenericModule::getPowerStepValues(int subchannelIndex, StepValues *stepValues) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getPowerStepValues(stepValues);
}

void GenericModule::setPowerEncoderMode(int subchannelIndex, EncoderMode encoderMode) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->setPowerEncoderMode(encoderMode);
}

void GenericModule::resetChannelHistory(int subchannelIndex) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->resetHistory();
}

uint32_t GenericModule::getCurrentHistoryValuePosition(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->getCurrentHistoryValuePosition();
}

void GenericModule::setChannelOperBits(int subchannelIndex, int bitMask, bool on) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->setOperBits(bitMask, on);
}

void GenericModule::setChannelQuesBits(int subchannelIndex, int bitMask, bool on) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->setQuesBits(bitMask, on);
}

#ifdef EEZ_PLATFORM_SIMULATOR
void GenericModule::setLoadEnabled(int subchannelIndex, bool state) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->simulator.setLoadEnabled(state);
}

void GenericModule::setLoad(int subchannelIndex, float load) {
    load = roundPrec(load, 0.001f);
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->simulator.setLoad(load);
}

bool GenericModule::getLoadEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->simulator.getLoadEnabled();
}

float GenericModule::getLoad(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->simulator.getLoad();
}

float GenericModule::getVoltProgExt(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->simulator.getVoltProgExt();
}

void GenericModule::setVoltProgExt(int subchannelIndex, float value) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->simulator.setVoltProgExt(value);
}
#endif

void GenericModule::dumpDebugVariables(int subchannelIndex, void *context) {
    PowerChannel::getBySlotIndex(ChannelAddress{slotIndex, subchannelIndex})->dumpDebugVariables((scpi_t *)context);
}

////////////////////////////////////////////////////////////////////////////////

Module *createModule(uint16_t moduleType) {
    GenericModule *module = new GenericModule();
    module->moduleType = moduleType;
    return module;
}

////////////////////////////////////////////////////////////////////////////////

// DIB SYNC line is shared by all DIB modules (both dib-dcp405 and dib-generic).
// It is set while channels outputs are enabled/disabled, see
// PowerChannel::executeOutputEnable.

#if defined(EEZ_PLATFORM_CM5_RASPI)

#define DIB_SYNC_GPIO_CHIP "/dev/gpiochip0"
#define DIB_SYNC_GPIO_OFFSET 27U

static int g_dibSyncFd = -1;
static bool g_dibSyncErrorReported = false;

static void reportDibSyncError(const char *operation) {
    // report only the first of consecutive errors
    if (!g_dibSyncErrorReported) {
        fprintf(stderr, "DIB SYNC: %s %s:%u failed: %s\n", operation, DIB_SYNC_GPIO_CHIP, DIB_SYNC_GPIO_OFFSET, strerror(errno));
        g_dibSyncErrorReported = true;
    }
}

// Requests DIB SYNC line as output, initially low.
static bool openDibSync() {
    if (g_dibSyncFd >= 0) {
        return true;
    }

    int chipFd = open(DIB_SYNC_GPIO_CHIP, O_RDONLY | O_CLOEXEC);
    if (chipFd < 0) {
        reportDibSyncError("open");
        return false;
    }

    struct gpio_v2_line_request request = {};
    request.offsets[0] = DIB_SYNC_GPIO_OFFSET;
    request.num_lines = 1;
    request.config.flags = GPIO_V2_LINE_FLAG_OUTPUT;
    request.config.num_attrs = 1;
    request.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
    request.config.attrs[0].attr.values = 0;
    request.config.attrs[0].mask = 1;
    snprintf(request.consumer, sizeof(request.consumer), "%s", "bb3-plus-dib-sync");

    if (ioctl(chipFd, GPIO_V2_GET_LINE_IOCTL, &request) < 0) {
        reportDibSyncError("request");
        close(chipFd);
        return false;
    }
    close(chipFd);

    g_dibSyncFd = request.fd;
    return true;
}

static void writeDibSync(bool value) {
    if (!openDibSync()) {
        return;
    }

    printf("%d: sync %d\n", dibSyncCnt, (int)value);    

    struct gpio_v2_line_values values = {};
    values.mask = 1;
    values.bits = value ? 1 : 0;
    if (ioctl(g_dibSyncFd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values) < 0) {
        reportDibSyncError("write");
        // request the line again on the next write
        close(g_dibSyncFd);
        g_dibSyncFd = -1;
        return;
    }

    g_dibSyncErrorReported = false;
}

#endif

static GenericModule *getGenericModule(int slotIndex) {
    Module *module = g_slots[slotIndex];
    return module && module->moduleType >= MODULE_TYPE_GENERIC ? (GenericModule *)module : nullptr;
}

void sendDibSync(bool *sendDibSyncToSlots) {
    // Fields queued before SYNC pulse must be processed by the modules before
    // the pulse. Modules in sendDibSyncToSlots get DIB_SYNC after the queued
    // fields and must acknowledge it, the others just get the queued fields.
    uint32_t seq = (uint32_t)dibSyncCnt;
    for (int i = 0; i < NUM_SLOTS; i++) {
        GenericModule *module = getGenericModule(i);
        if (module) {
            if (sendDibSyncToSlots[i]) {
                module->sendDibSyncField(seq);
            } else {
                module->flushFrame();
            }
        }
    }

    uint32_t startTime = millis();
    for (;;) {
        bool allAcked = true;
        for (int i = 0; i < NUM_SLOTS; i++) {
            GenericModule *module = getGenericModule(i);
            if (module && sendDibSyncToSlots[i] && !module->isDibSyncAckReceived()) {
                allAcked = false;
            }
        }
        if (allAcked) {
            break;
        }

        if (millis() - startTime >= DIB_SYNC_ACK_TIMEOUT_MS) {
            for (int i = 0; i < NUM_SLOTS; i++) {
                GenericModule *module = getGenericModule(i);
                if (module && sendDibSyncToSlots[i] && !module->isDibSyncAckReceived()) {
                    printf("DIB%d: DIB_SYNC_ACK %u timeout\n", i + 1, (unsigned)seq);
                }
            }
            break;
        }

        for (int i = 0; i < NUM_SLOTS; i++) {
            GenericModule *module = getGenericModule(i);
            if (module && sendDibSyncToSlots[i] && !module->isDibSyncAckReceived()) {
                module->receiveFrames(1);
            }
        }
    }

    // send pulse
#if defined(EEZ_PLATFORM_STM32)
    HAL_GPIO_WritePin(DIB_SYNC_GPIO_Port, DIB_SYNC_Pin, GPIO_PIN_SET);
    osDelay(1);
    HAL_GPIO_WritePin(DIB_SYNC_GPIO_Port, DIB_SYNC_Pin, GPIO_PIN_RESET);
#elif defined(EEZ_PLATFORM_CM5_RASPI)
    writeDibSync(true);
    osDelay(1);
    writeDibSync(false);
    printf("%d: -------------\n", dibSyncCnt);
#endif

    dibSyncCnt++;
}


} // namespace dib_generic
} // namespace eez