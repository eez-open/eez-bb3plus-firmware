/*
 * EEZ Modular Firmware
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

#include <eez/conf-internal.h>

#include <new>
#include <assert.h>
#include <string.h>
#include <stdio.h>

#include <bb3/dib-dcp405/dib-dcp405.h>

#include <eez/core/unit.h>

#include <bb3/function_generator.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/profile.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/trigger.h>
#include <bb3/psu/gui/psu.h>
#include <bb3/psu/gui/edit_mode.h>

#include <bb3/scpi/regs.h>

#include <bb3/system.h>
#include <bb3/index.h>

#include <eez/gui/gui.h>

#include <bb3/gui/document.h>

#include "sync.h"

#define SIGNIFICANT_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF 0.1f
#define ERROR_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF 0.6f

#define CURRENT_WHEN_CHANNEL_IS_OFF 0.002f

namespace eez {

using namespace gui;
using namespace psu;

namespace dcp405 {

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

struct DcpChannel : public Channel {
	Sync sync;

    float uSet = 0;
	float iSet = 0;

	float uBeforeBalancing = NAN;
	float iBeforeBalancing = NAN;

	float U_CAL_POINTS[2];
	float I_CAL_POINTS[2];
	float I_LOW_RANGE_CAL_POINTS[2];

    bool valueBalancing = false;

    int16_t m_uLastMonDac;
    int16_t m_iLastMonDac;

    uint16_t gpio;
	bool testBit(int io_bit) { return (gpio & (1 << io_bit)) ? true : false; }
    void changeBit(int io_bit, bool set) { gpio = set ? (gpio | (1 << io_bit)) : (gpio & ~(1 << io_bit)); }

    DcpChannel(uint8_t slotIndex, uint8_t channelIndex, uint8_t subchannelIndex)
        : Channel(slotIndex, channelIndex, subchannelIndex)
    {
		sync.slotIndex = slotIndex;
		sync.channelIndex = channelIndex;
		sync.init();

		channelHistory = new ChannelHistory(*this);
	}
	
	void getParams(uint16_t moduleRevision) override {
		params.U_MIN = 0.0f;
		params.U_DEF = 0.0f;
		params.U_MAX = 40.0f;
		params.U_CAL_NUM_POINTS = 2;
		params.U_CAL_POINTS = U_CAL_POINTS;

		params.U_MIN_STEP = 0.01f;
		params.U_DEF_STEP = 0.1f;
		params.U_MAX_STEP = 5.0f;

		U_CAL_POINTS[0] = 0.3f;
		U_CAL_POINTS[1] = 38.0f;
		params.U_CAL_NUM_POINTS = 2;
		params.U_CAL_POINTS = U_CAL_POINTS;
		params.U_CAL_I_SET = 0.1f;

		params.I_MIN = 0.0f;
		params.I_DEF = 0.0f;
		params.I_MAX = 5.0f;

		params.I_MON_MIN = -5.0f;
		
		params.I_MIN_STEP = 0.01f;
		params.I_DEF_STEP = 0.01f;
		params.I_MAX_STEP = 1.0f; 
		
		I_CAL_POINTS[0] = 0.05f;
		I_CAL_POINTS[1] = 4.8f;
		params.I_CAL_NUM_POINTS = 2;
		params.I_CAL_POINTS = I_CAL_POINTS;
		params.I_CAL_U_SET = 30.0f;

		I_LOW_RANGE_CAL_POINTS[0] = I_CAL_POINTS[0] / 100;
		I_LOW_RANGE_CAL_POINTS[1] = I_CAL_POINTS[1] / 100;
		params.I_LOW_RANGE_CAL_NUM_POINTS = 2;
		params.I_LOW_RANGE_CAL_POINTS = I_LOW_RANGE_CAL_POINTS;
		params.I_LOW_RANGE_CAL_U_SET = 30.0f;

		params.OVP_DEFAULT_STATE = true;
		params.OVP_MIN_DELAY = 0.0f;
		params.OVP_DEFAULT_DELAY = 0.0f;
		params.OVP_MAX_DELAY = 10.0f;

		params.OCP_DEFAULT_STATE = false;
		params.OCP_MIN_DELAY = 0.0f;
		params.OCP_DEFAULT_DELAY = 0.02f;
		params.OCP_MAX_DELAY = 10.0f;

		params.OPP_DEFAULT_STATE = false;
		params.OPP_MIN_DELAY = 1.0f;
		params.OPP_DEFAULT_DELAY = 10.0f;
		params.OPP_MAX_DELAY = 300.0f;
		params.OPP_MIN_LEVEL = 0.0f;
		params.OPP_DEFAULT_LEVEL = 155.0f;

		params.PTOT = 155.0f;

		params.U_RESOLUTION = 0.005f;
		params.U_RESOLUTION_DURING_CALIBRATION = 0.0001f;
		params.I_RESOLUTION = 0.0005f;
		params.I_RESOLUTION_DURING_CALIBRATION = 0.00001f;
		params.I_LOW_RESOLUTION = 0.000005f;
		params.I_LOW_RESOLUTION_DURING_CALIBRATION = 0.0000001f;
		params.P_RESOLUTION = 0.001f;

		params.VOLTAGE_GND_OFFSET = 0.8267f;
		params.CURRENT_GND_OFFSET = 0.1042f;

		params.CALIBRATION_DATA_TOLERANCE_PERCENT = 15.0f;

		params.CALIBRATION_MID_TOLERANCE_PERCENT = 1.0f;

		params.features = CH_FEATURE_VOLT | CH_FEATURE_CURRENT | CH_FEATURE_POWER | CH_FEATURE_OE | 
			CH_FEATURE_RPROG | CH_FEATURE_RPOL | 
			CH_FEATURE_CURRENT_DUAL_RANGE | CH_FEATURE_HW_OVP | CH_FEATURE_COUPLING;

		params.MON_REFRESH_RATE_MS = 250;

		params.U_RAMP_DURATION_MIN_VALUE = 0.002f;

		params.OCP_TRIP_LEVEL_PERCENT = 99.9f;
		params.OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE = 0.0005f;
		params.OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE = 0.000005f;
	}

	void init() {
		channel_dispatcher::setTestResult(slotAndSubchannelIndex.slotIndex, TEST_NONE);
	}

	void onPowerDown() override {
		Channel::onPowerDown();
		channel_dispatcher::setTestResult(slotAndSubchannelIndex.slotIndex, TEST_FAILED);
	}

	void reset(bool resetLabelAndColor) override {
		Channel::reset(resetLabelAndColor);

		uSet = 0;
		iSet = 0;

		uBeforeBalancing = NAN;
		iBeforeBalancing = NAN;
	}

	bool test() override {
        if (!channel_dispatcher::isModuleEnabled(slotAndSubchannelIndex.slotIndex)) {
            return true;
        }

		channel_dispatcher::setTestResult(slotAndSubchannelIndex.slotIndex, TEST_NONE);

        flags.powerOk = 1;

        init();

        doRemoteSensingEnable(false);
        doRemoteProgrammingEnable(false);

		channel_dispatcher::setTestResult(slotAndSubchannelIndex.slotIndex, TEST_OK);

		if (getTestResult() == TEST_OK) {
			if (!temp_sensor::sensors[temp_sensor::CH1 + channelIndex].test()) {
				channel_dispatcher::setTestResult(slotAndSubchannelIndex.slotIndex, TEST_FAILED);
			}
		}

		return isOk();
	}

	void tickSpecific() override {
    	sync.m_is_on = isOutputEnabled();

		updateFunctionGeneratorOutput();

		sync.tick();

#if !CONF_SKIP_PWRGOOD_TEST
		if (!sync.m_PWRGOOD) {
			DebugTrace("Ch%d PWRGOOD bit changed to 0, gpio=%d\n", channelIndex + 1, (int)gpio);
			generateChannelError(SCPI_ERROR_CH1_FAULT_DETECTED, channelIndex);
			powerDownOnlyPowerChannels();
			return;
		}
#endif

		float uLastMon = remap(sync.m_u_mon_dac, 0, 0, (1 << 23) - 1, 40.0f);
		onAdcData(ADC_DATA_TYPE_U_MON, uLastMon);

		float iLastMon = remap(sync.m_i_mon_dac, 0, 0, (1 << 23) - 1, 5.0f);
		onAdcData(ADC_DATA_TYPE_I_MON, iLastMon);

		m_uLastMonDac = remap(sync.m_u_set_dac, 0, 0, (1 << 23) - 1, 40.0f);
		onAdcData(ADC_DATA_TYPE_U_MON_DAC, m_uLastMonDac);
		
		m_iLastMonDac = remap(sync.m_i_set_dac, 0, 0, (1 << 23) - 1, 5.0f);
		onAdcData(ADC_DATA_TYPE_I_MON_DAC, m_iLastMonDac);

        if (channelIndex < 2 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
            unsigned cvMode = isInCvMode() ? 1 : 0;
            if (cvMode != flags.cvMode) {
                restoreVoltageToValueBeforeBalancing(psu::Channel::get(channelIndex == 0 ? 1 : 0));
            }
        }

        if (channelIndex < 2 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
            unsigned ccMode = isInCcMode() ? 1 : 0;
		    if (ccMode != flags.ccMode) {
				restoreCurrentToValueBeforeBalancing(psu::Channel::get(channelIndex == 0 ? 1 : 0));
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

	void setOutputEnable(bool enable, uint16_t tasks) override {
		if (enable) {
			// OE
			if (tasks & OUTPUT_ENABLE_TASK_OE) {
				changeBit(IO_BIT_OUT_OVP_ENABLE, false);
				changeBit(IO_BIT_OUT_OUTPUT_ENABLE, true);
			}
			
			// DAC
			if (tasks & OUTPUT_ENABLE_TASK_DAC) {
				// ramp::executionStart() (psu/ramp.cpp) runs earlier in this same
				// trigger-start call and, for a hardware ramp, already put this
				// resource's OutputValue into RAMP mode via sync.setVoltageRamp()/
				// setCurrentRamp(). Don't stomp that with a FIXED command at the
				// (already-armed) set point here - DCP405+ would never see the
				// ramp at all, just jump straight to the target value.
				if (!sync.isVoltageRampActive()) {
					sync.setVoltage(uSet);
				}
				if (!sync.isCurrentRampActive()) {
					sync.setCurrent(iSet);
				}
			}

			// Current range
			if (tasks & OUTPUT_ENABLE_TASK_CURRENT_RANGE) {
				doSetCurrentRange();
			}
			
			// OVP
			if (tasks & OUTPUT_ENABLE_TASK_OVP) {
				changeBit(IO_BIT_OUT_OVP_ENABLE, true);
			}
		} else {
			// OVP
			if (tasks & OUTPUT_ENABLE_TASK_OVP) {
				if (isHwOvpEnabled()) {
					// OVP has to be disabled before OE deactivation
					changeBit(IO_BIT_OUT_OVP_ENABLE, false);
				}
			}

			// DAC
			if (tasks & OUTPUT_ENABLE_TASK_DAC) {
				sync.setDacVoltage(0);

                sync.setCurrent(getCalibratedCurrent(CURRENT_WHEN_CHANNEL_IS_OFF)); // set 1.0 mA to prevent both CC and CV leds on when channel is off
            }

			// OE
			if (tasks & OUTPUT_ENABLE_TASK_OE) {
				changeBit(IO_BIT_OUT_OUTPUT_ENABLE, false);

				u.resetMonValues();
				i.resetMonValues();
			}

			// Current range
			if (tasks & OUTPUT_ENABLE_TASK_CURRENT_RANGE) {
				doSetCurrentRange();
			}
		}

		if (tasks & OUTPUT_ENABLE_TASK_FINALIZE) {
			if (channelIndex == 0 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
				changeBit(IO_BIT_OUT_OE_UNCOUPLED_LED, false);
				changeBit(IO_BIT_OUT_OE_COUPLED_LED, enable);
			} else if (channelIndex == 1 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
				changeBit(IO_BIT_OUT_OE_UNCOUPLED_LED, false);
				changeBit(IO_BIT_OUT_OE_COUPLED_LED, false);
			} else if (channelIndex == 0 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
				changeBit(IO_BIT_OUT_OE_UNCOUPLED_LED, false);
				changeBit(IO_BIT_OUT_OE_COUPLED_LED, enable);
			} else if (channelIndex == 1 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
				changeBit(IO_BIT_OUT_OE_UNCOUPLED_LED, false);
				changeBit(IO_BIT_OUT_OE_COUPLED_LED, false);
			} else if (channelIndex < 2 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SPLIT_RAILS) {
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
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
		return true;
#else
		return false;
#endif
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
		if (outputEnabled && function_generator::isActive() && channel_dispatcher::getVoltageTriggerMode(slotAndSubchannelIndex) == TRIGGER_MODE_FUNCTION_GENERATOR) {
			auto waveformParameters = function_generator::getWaveformParameters(slotAndSubchannelIndex, 0);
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
		if (outputEnabled && function_generator::isActive() && channel_dispatcher::getCurrentTriggerMode(slotAndSubchannelIndex) == TRIGGER_MODE_FUNCTION_GENERATOR) {
			auto waveformParameters = function_generator::getWaveformParameters(slotAndSubchannelIndex, 1);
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

    static void voltageBalancing(psu::Channel &channel) {
        DcpChannel &dcpChannel = (DcpChannel &)channel;
        if (isNaN(dcpChannel.uBeforeBalancing)) {
            dcpChannel.uBeforeBalancing = channel.u.set;
        }
        dcpChannel.valueBalancing = true;

        channel.doSetVoltage(
        	channel.roundChannelValue(
        		UNIT_VOLT,
        		(psu::Channel::get(0).u.mon_last + psu::Channel::get(1).u.mon_last) / 2
			)
		);

        dcpChannel.valueBalancing = false;
    }

    static void currentBalancing(psu::Channel &channel) {
        DcpChannel &dcpChannel = (DcpChannel &)channel;
        if (isNaN(dcpChannel.iBeforeBalancing)) {
            dcpChannel.iBeforeBalancing = channel.i.set;
        }
        dcpChannel.valueBalancing = true;

        channel.doSetCurrent(
        	channel.roundChannelValue(
        		UNIT_AMPER,
        		(psu::Channel::get(0).i.mon_last + psu::Channel::get(1).i.mon_last) / 2
			)
		);

        dcpChannel.valueBalancing = false;
    }

    static void restoreVoltageToValueBeforeBalancing(psu::Channel &channel) {
        DcpChannel &dcpChannel = (DcpChannel &)channel;
        if (!isNaN(dcpChannel.uBeforeBalancing)) {
            // DebugTrace("Restore voltage to value before balancing: %f", uBeforeBalancing);
            channel.setVoltage(dcpChannel.uBeforeBalancing);
            dcpChannel.uBeforeBalancing = NAN;
        }
    }

    static void restoreCurrentToValueBeforeBalancing(psu::Channel &channel) {
        DcpChannel &dcpChannel = (DcpChannel &)channel;
        if (!isNaN(dcpChannel.iBeforeBalancing)) {
            // DebugTrace("Restore current to value before balancing: %f", index, iBeforeBalancing);
            channel.setCurrent(dcpChannel.iBeforeBalancing);
            dcpChannel.iBeforeBalancing = NAN;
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
			stepValues->encoderSettings.range = 0.05f;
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
		if (u * i > channel_dispatcher::getPowerLimit(this->slotAndSubchannelIndex)) {
			if (err) {
				*err = SCPI_ERROR_POWER_LIMIT_EXCEEDED;
			}
			return true;
		}
		return false;
	}

	float readTemperature() override;

	int getAdvancedOptionsPageId() override {
		return eez::gui::PAGE_ID_CH_SETTINGS_ADV_OPTIONS;
	}

	void dumpDebugVariables(scpi_t *context) override {
		char buffer[100];

		snprintf(buffer, sizeof(buffer), "CH%d U_DAC = %d", channelIndex + 1, (int)sync.m_uLastValue);
		SCPI_ResultText(context, buffer);

		snprintf(buffer, sizeof(buffer), "CH%d U_MON = %d", channelIndex + 1, (int)u.mon_adc);
		SCPI_ResultText(context, buffer);

		snprintf(buffer, sizeof(buffer), "CH%d U_MON_DAC = %d", channelIndex + 1, (int)m_uLastMonDac);
		SCPI_ResultText(context, buffer);

		snprintf(buffer, sizeof(buffer), "CH%d I_DAC = %d", channelIndex + 1, (int)sync.m_iLastValue);
		SCPI_ResultText(context, buffer);

		snprintf(buffer, sizeof(buffer), "CH%d I_MON = %d", channelIndex + 1, (int)i.mon_adc);
		SCPI_ResultText(context, buffer);

		snprintf(buffer, sizeof(buffer), "CH%d I_MON_DAC = %d", channelIndex + 1, (int)m_iLastMonDac);
		SCPI_ResultText(context, buffer);
	}

    bool isSignificantInputVoltageDetectedWhenChannellIsOff() {
        return u.mon > SIGNIFICANT_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF;
    }

    bool isErrorInputVoltageDetectedWhenChannellIsOff() override {
        if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
            auto otherChannelIndex = channelIndex == 0 ? 1 : 0;
            auto &otherChannel = Channel::get(otherChannelIndex);
            return u.mon + otherChannel.u.mon > ERROR_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF;
        }
        return u.mon > ERROR_INPUT_VOLTAGE_WHEN_CHANNEL_IS_OFF;
    }    
};

struct DcpModule : public PsuModule {
public:
	float temperature = 0;

	DcpModule() {
		moduleType = MODULE_TYPE_DCP405;
		moduleName = "DCP405";
		moduleBrand = "Envox";
		latestModuleRevision = MODULE_REVISION_DCP405_PLUS_R1B1;
		flashMethod = FLASH_METHOD_NONE;
		spiBaudRatePrescaler = 0;
		spiCrcCalculationEnable = false;
		numPowerChannels = 1;
		numOtherChannels = 0;
		isResyncSupported = false;

		firmareBasedModule = false;
	}

	void boot() override {
		PsuModule::boot();

		persist_conf::loadSerialNo(slotIndex);
	}

	Module *createModule() override {
		return new DcpModule();
	}

	Channel *createPowerChannel(int slotIndex, int channelIndex, int subchannelIndex) override {
		void *buffer = malloc(sizeof(DcpChannel));
		memset(buffer, 0, sizeof(DcpChannel));
		return new (buffer) DcpChannel(slotIndex, channelIndex, subchannelIndex);
	}

	void initChannels() override {
		if (!enabled) {
			return;
		}
		auto channel = (DcpChannel *)Channel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, 0});
		channel->init();
	}

	int getSlotView(SlotViewType slotViewType, int slotIndex, int cursor) override {
		int isVert = persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_NUMERIC || persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_VERT_BAR;
		Channel &channel = Channel::get(cursor);

		if (slotViewType == SLOT_VIEW_TYPE_DEFAULT || slotViewType == SLOT_VIEW_TYPE_DEFAULT_2COL) {
			if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES && channel.channelIndex == 1) {
				if (persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_NUMERIC || persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_VERT_BAR) {
					return PAGE_ID_DIB_DCP405_SLOT_DEF_1CH_VERT_COUPLED_SERIES;
				} else {
					return PAGE_ID_DIB_DCP405_SLOT_DEF_1CH_HORZ_COUPLED_SERIES;
				}
			} else if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL && channel.channelIndex == 1) {
				if (persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_NUMERIC || persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_VERT_BAR) {
					return PAGE_ID_DIB_DCP405_SLOT_DEF_1CH_VERT_COUPLED_PARALLEL;
				} else {
					return PAGE_ID_DIB_DCP405_SLOT_DEF_1CH_HORZ_COUPLED_PARALLEL;
				}
			} else if (persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_NUMERIC) {
				return channel.isOutputEnabled() ? PAGE_ID_DIB_DCP405_SLOT_DEF_1CH_NUM_ON : PAGE_ID_DIB_DCP405_SLOT_DEF_1CH_VERT_OFF;
			} else if (persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_VERT_BAR) {
				return channel.isOutputEnabled() ? PAGE_ID_DIB_DCP405_SLOT_DEF_1CH_VBAR_ON : PAGE_ID_DIB_DCP405_SLOT_DEF_1CH_VERT_OFF;
			} else if (persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_HORZ_BAR) {
				return channel.isOutputEnabled() ? PAGE_ID_DIB_DCP405_SLOT_DEF_1CH_HBAR_ON : PAGE_ID_DIB_DCP405_SLOT_DEF_1CH_HORZ_OFF;
			} else if (persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_YT) {
				return channel.isOutputEnabled() ? PAGE_ID_DIB_DCP405_SLOT_DEF_1CH_YT_ON : PAGE_ID_DIB_DCP405_SLOT_DEF_1CH_HORZ_OFF;
			} else {
				return isVert ? PAGE_ID_SLOT_ERROR : PAGE_ID_SLOT_ERROR;
			}
		}

		assert(slotViewType == SLOT_VIEW_TYPE_MAX);
		return PAGE_ID_DIB_DCP405_SLOT_MAX;
	}

    int getLabelsAndColorsPageId() override {
        return getTestResult() == TEST_OK ? PAGE_ID_DIB_DCP405_LABELS_AND_COLORS : PAGE_ID_NONE;
    }

	const char *getPinoutFile() override {
		return "dcp405_pinout.jpg";
	}

    void getFunctionGeneratorFrequencyInfo(int subchannelIndex, int resourceIndex, float &min, float &max, StepValues *stepValues) override {
        min = 0.01f;
        max = 200.0f;

        if (stepValues) {
            static float values[] = { 0.01f, 0.1f, 1.0f, 10.0f };
            stepValues->values = values;
            stepValues->count = sizeof(values) / sizeof(float);
            stepValues->unit = UNIT_HERTZ;
        }
    }
};

static DcpModule g_dcpModule;
Module *g_module = &g_dcpModule;

float DcpChannel::readTemperature() {
	return 25.0f;
}

bool isDacRampActive() {
	for (int i = 0; i < CH_NUM; i++) {
		auto &channel = Channel::get(i);
		if (channel_dispatcher::getModuleType(channel.slotAndSubchannelIndex.slotIndex) == MODULE_TYPE_DCP405) {
			if (((DcpChannel&)channel).sync.isRampActive()) {
				return true;
			}
		}
	}
	return false;
}

void tickDacRamp() {
	// Nothing to do here: the ramp itself is executed by the DCP405+ onboard
	// MCU (see psu::ramp::executionStart/tick and Sync::setVoltageRamp), BB3+
	// only needs isDacRampActive() above to keep the fast tick enabled while
	// a hardware ramp is in progress.
}

} // namespace dcp405

namespace gui {

using namespace dcp405;
using namespace psu::gui;

void data_dib_dcp405_channel_off_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto cursor = widgetCursor.cursor;
        int iChannel = cursor >= 0 ? cursor : (g_channel ? g_channel->channelIndex : 0);
        auto &channel = (DcpChannel &)Channel::get(iChannel);
        value =
            channel.isErrorInputVoltageDetectedWhenChannellIsOff() ? 2 :
            channel.isSignificantInputVoltageDetectedWhenChannellIsOff() ? 1 :
            0;
    }
}

} // namespace gui

} // namespace eez
