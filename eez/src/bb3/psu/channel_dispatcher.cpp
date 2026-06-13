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

#include <float.h>
#include <assert.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/calibration.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/event_queue.h>
#include <bb3/psu/list_program.h>
#include <bb3/psu/gui/psu.h>
#include <bb3/scpi/regs.h>
#include <bb3/psu/temperature.h>
#include <bb3/psu/trigger.h>
#include <bb3/index.h>
#include <bb3/system.h>
#include <bb3/function_generator.h>
#include <bb3/bp3c/io_exp.h>

#include <bb3/gui/document.h>

namespace eez {
namespace psu {
namespace channel_dispatcher {

////////////////////////////////////////////////////////////////////////////////
// Helper functions - not implemented in any Module.
////////////////////////////////////////////////////////////////////////////////

static CouplingType g_couplingType = COUPLING_TYPE_NONE;
CouplingType getCouplingType() {
    return g_couplingType;
}

bool isCouplingTypeAllowed(CouplingType couplingType, int *err) {
    if (couplingType == COUPLING_TYPE_NONE) {
        return true;
    }

    if (couplingType == COUPLING_TYPE_COMMON_GND) {
        int n = 0;

        for (int i = 0; i < CH_NUM; i++) {
            PowerChannel &channel = PowerChannel::get(i);
            if (channel.isOk() && channel.channelAddress.subchannelIndex == 0) {
                n++;
            }
        }

        if (n < 2) {
            if (err) {
                *err = SCPI_ERROR_HARDWARE_ERROR;
            }
            return false;
        }
    } else {
        if (CH_NUM < 2 || PowerChannel::get(0).channelAddress.slotIndex != 0 || PowerChannel::get(1).channelAddress.slotIndex != 1) {
            if (err) {
                *err = SCPI_ERROR_HARDWARE_MISSING;
            }
            return false;
        }

        if (
            !PowerChannel::get(0).isOk() || 
            !(PowerChannel::get(0).params.features & CH_FEATURE_COUPLING) || 
            !PowerChannel::get(1).isOk() ||
            !(PowerChannel::get(1).params.features & CH_FEATURE_COUPLING)
        ) {
            if (err) {
                *err = SCPI_ERROR_HARDWARE_ERROR;
            }
            return false;
        }
    }

    return true;
}

static int g_setCouplingTypeErr;
bool setCouplingType(CouplingType couplingType, int *err) {
    if (g_couplingType != couplingType) {
        if (!isCouplingTypeAllowed(couplingType, err)) {
            return false;
        }

        if (!isPsuThread()) {
            sendMessageToPsu(PSU_MESSAGE_SET_COUPLING_TYPE, couplingType);
        } else {
            setCouplingTypeInPsuThread(couplingType);
        }

        if (g_setCouplingTypeErr != SCPI_RES_OK) {
            if (err) {
                *err = g_setCouplingTypeErr;
            }
            return false;
        }

        return true;
    }

    return true;
}

bool additionalCheckForCouplingType(CouplingType couplingType, int *err) {
    PowerChannel &ch1 = PowerChannel::get(0);
    PowerChannel &ch2 = PowerChannel::get(1);

#if defined(EEZ_PLATFORM_STM32)
    if (!ch1.isVoltageCalibrationExists() || !ch1.isCurrentCalibrationExists(0) || !ch1.isCurrentCalibrationExists(1)) {
        if (err) {
            *err = SCPI_ERROR_CH1_NOT_CALIBRATED;
        }
        return false;
    }

    if (!ch2.isVoltageCalibrationExists() || !ch2.isCurrentCalibrationExists(0) || !ch2.isCurrentCalibrationExists(1)) {
        if (err) {
            *err = SCPI_ERROR_CH2_NOT_CALIBRATED;
        }
        return false;
    }
#endif // EEZ_PLATFORM_STM32

    ch1.calibrationEnableNoEvent(true);
    ch2.calibrationEnableNoEvent(true);

    return true;
}

void setCouplingTypeInPsuThread(CouplingType couplingType) {
    trigger::abort();

    disableOutputForAllChannels();

    if (couplingType == COUPLING_TYPE_PARALLEL || couplingType == COUPLING_TYPE_SERIES) {
        for (int i = 0; i < 2; ++i) {
            PowerChannel &channel = PowerChannel::get(i);

            channel.remoteSensingEnable(false);
            channel.remoteProgrammingEnable(false);

            channel.setVoltageTriggerMode(TRIGGER_MODE_FIXED);
            channel.setCurrentTriggerMode(TRIGGER_MODE_FIXED);
            channel.setTriggerOutputState(true);
            channel.setTriggerOnListStop(TRIGGER_ON_LIST_STOP_OUTPUT_OFF);

            list::resetChannelList(channel);

            channel.setVoltage(getUMin(channel.channelAddress));
            channel.setVoltageLimit(MIN(PowerChannel::get(0).getVoltageLimit(), PowerChannel::get(1).getVoltageLimit()));

            channel.setCurrent(getIMin(channel.channelAddress));
            channel.setCurrentLimit(MIN(PowerChannel::get(0).getCurrentLimit(), PowerChannel::get(1).getCurrentLimit()));

            channel.u.triggerLevel = getUMin(channel.channelAddress);
            channel.i.triggerLevel = getIMin(channel.channelAddress);

            channel.prot_conf.flags.u_state = PowerChannel::get(0).prot_conf.flags.u_state || PowerChannel::get(1).prot_conf.flags.u_state ? 1 : 0;
            if (channel.params.features & CH_FEATURE_HW_OVP) {
                channel.prot_conf.flags.u_type = PowerChannel::get(0).prot_conf.flags.u_type || PowerChannel::get(1).prot_conf.flags.u_type ? 1 : 0;
            }
            channel.prot_conf.u_level = MIN(PowerChannel::get(0).prot_conf.u_level, PowerChannel::get(1).prot_conf.u_level);
            channel.prot_conf.u_delay = MIN(PowerChannel::get(0).prot_conf.u_delay, PowerChannel::get(1).prot_conf.u_delay);

            channel.prot_conf.flags.i_state = PowerChannel::get(0).prot_conf.flags.i_state || PowerChannel::get(1).prot_conf.flags.i_state ? 1 : 0;
            channel.prot_conf.i_delay = MIN(PowerChannel::get(0).prot_conf.i_delay, PowerChannel::get(1).prot_conf.i_delay);

            channel.prot_conf.flags.p_state = PowerChannel::get(0).prot_conf.flags.p_state || PowerChannel::get(1).prot_conf.flags.p_state ? 1 : 0;
            channel.prot_conf.p_level = MIN(PowerChannel::get(0).prot_conf.p_level, PowerChannel::get(1).prot_conf.p_level);
            channel.prot_conf.p_delay = MIN(PowerChannel::get(0).prot_conf.p_delay, PowerChannel::get(1).prot_conf.p_delay);

            temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].prot_conf.state = temperature::sensors[temp_sensor::CH1].prot_conf.state || temperature::sensors[temp_sensor::CH2].prot_conf.state ? 1 : 0;
            temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].prot_conf.level = MIN(temperature::sensors[temp_sensor::CH1].prot_conf.level, temperature::sensors[temp_sensor::CH2].prot_conf.level);
            temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].prot_conf.delay = MIN(temperature::sensors[temp_sensor::CH1].prot_conf.delay, temperature::sensors[temp_sensor::CH2].prot_conf.delay);

            if (i == 1) {
                PowerChannel &channel1 = PowerChannel::get(0);
                channel.displayValues[0] = channel1.displayValues[0];
				channel.displayValues[1] = channel1.displayValues[1];
                channel.ytViewRate = channel1.ytViewRate;

                channel.u.rampDuration = channel1.u.rampDuration;
            }

            channel.setCurrentRangeSelectionMode(CURRENT_RANGE_SELECTION_USE_BOTH);
            channel.enableAutoSelectCurrentRange(false);

            channel.flags.trackingEnabled = false;

            channel.resetHistory();
        }

        if (persist_conf::isMaxView() && persist_conf::getMaxSlotIndex() == PowerChannel::get(1).channelAddress.slotIndex) {
            persist_conf::setMaxSlotIndex(PowerChannel::get(0).channelAddress.slotIndex);
        }

        // disable tracking if only 1 channel left in tracking mode
        int numTrackingChannels = 0;
        for (int i = 0; i < CH_NUM; i++) {
            PowerChannel &channel = PowerChannel::get(i);
            if (channel.flags.trackingEnabled) {
                numTrackingChannels++;
            }
        }
        if (numTrackingChannels == 1) {
            for (int i = 0; i < CH_NUM; i++) {
                PowerChannel &channel = PowerChannel::get(i);
                if (channel.flags.trackingEnabled) {
                    channel.flags.trackingEnabled = false;
                    break;
                }
            }
        }

        function_generator::removePowerChannels();

        if (!additionalCheckForCouplingType(couplingType, &g_setCouplingTypeErr)) {
            return;
        }
    } else {
        if (g_couplingType == COUPLING_TYPE_PARALLEL || g_couplingType == COUPLING_TYPE_SERIES) {
            for (int i = 0; i < 2; ++i) {
                PowerChannel &channel = PowerChannel::get(i);
                channel.reset(false /* do not reset label and color */);
            }

            function_generator::removePowerChannels();
        }
    }

    g_couplingType = couplingType;
    bp3c::io_exp::switchChannelCoupling(g_couplingType);

    if (g_couplingType == COUPLING_TYPE_PARALLEL) {
        event_queue::pushEvent(event_queue::EVENT_INFO_COUPLED_IN_PARALLEL);
    } else if (g_couplingType == COUPLING_TYPE_SERIES) {
        event_queue::pushEvent(event_queue::EVENT_INFO_COUPLED_IN_SERIES);
    } else if (g_couplingType == COUPLING_TYPE_COMMON_GND) {
        event_queue::pushEvent(event_queue::EVENT_INFO_COUPLED_IN_COMMON_GND);
    } else if (g_couplingType == COUPLING_TYPE_SPLIT_RAILS) {
        event_queue::pushEvent(event_queue::EVENT_INFO_COUPLED_IN_SPLIT_RAILS);
    } else {
        event_queue::pushEvent(event_queue::EVENT_INFO_CHANNELS_UNCOUPLED);
    }

    setOperBits(OPER_GROUP_PARALLEL, g_couplingType == COUPLING_TYPE_PARALLEL);
    setOperBits(OPER_GROUP_SERIAL, g_couplingType == COUPLING_TYPE_SERIES);
    setOperBits(OPER_GROUP_COMMON_GND, g_couplingType == COUPLING_TYPE_COMMON_GND);
    setOperBits(OPER_GROUP_SPLIT_RAILS, g_couplingType == COUPLING_TYPE_SPLIT_RAILS);

    delay(100); // Huge pause that allows relay contacts to debounce

    g_setCouplingTypeErr = SCPI_RES_OK;
}

void setTrackingChannels(uint16_t trackingEnabled) {
    if (!isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_SET_TRACKING_CHANNELS, trackingEnabled);
    } else {
        bool resetTrackingChannels = false;
        for (int i = 0; i < CH_NUM; i++) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            unsigned wasEnabled = trackingChannel.flags.trackingEnabled;
            trackingChannel.flags.trackingEnabled = (trackingEnabled & (1 << i)) ? 1 : 0;
            if (!wasEnabled && trackingChannel.flags.trackingEnabled) {
                resetTrackingChannels = true;
            }
        }

        if (resetTrackingChannels) {
            event_queue::pushEvent(event_queue::EVENT_INFO_CHANNELS_TRACKED);

            trigger::abort();

            float uMin = 0;
            float iMin = 0;

            float voltageLimit = FLT_MAX;
            float currentLimit = FLT_MAX;

            float uDef = FLT_MAX;
            float iDef = FLT_MAX;

            int u_state = 0;
            int u_type = 0;
            float u_level = FLT_MAX;
            float u_delay = FLT_MAX;

            int i_state = 0;
            float i_delay = FLT_MAX;

            int p_state = 0;
            float p_level = FLT_MAX;
            float p_delay = FLT_MAX;

            int t_state = 0;
            float t_level = FLT_MAX;
            float t_delay = FLT_MAX;

            for (int i = 0; i < CH_NUM; i++) {
                PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    uMin = MAX(uMin, getUMin(trackingChannel.channelAddress));
                    iMin = MAX(iMin, getIMin(trackingChannel.channelAddress));
                    
                    voltageLimit = MIN(voltageLimit, trackingChannel.getVoltageLimit());
                    currentLimit = MIN(currentLimit, trackingChannel.getCurrentLimit());
                    
                    uDef = MIN(uDef, trackingChannel.u.def);
                    iDef = MIN(iDef, trackingChannel.i.def);

                    if (trackingChannel.prot_conf.flags.u_state) {
                        u_state = 1;
                    }
                    if (trackingChannel.prot_conf.flags.u_type) {
                        u_type = 1;
                    }
                    u_level = MIN(u_level, trackingChannel.prot_conf.u_level);
                    u_delay = MIN(u_delay, trackingChannel.prot_conf.u_delay);

                    if (trackingChannel.prot_conf.flags.i_state) {
                        i_state = 1;
                    }
                    i_delay = MIN(i_delay, trackingChannel.prot_conf.i_delay);

                    if (trackingChannel.prot_conf.flags.p_state) {
                        p_state = 1;
                    }
                    p_level = MIN(p_level, trackingChannel.prot_conf.p_level);
                    p_delay = MIN(p_delay, trackingChannel.prot_conf.p_delay);

                    if (temperature::sensors[temp_sensor::CH1 + i].prot_conf.state) {
                        t_state = 1;
                    }
                    t_level = MIN(t_level, temperature::sensors[temp_sensor::CH1 + i].prot_conf.level);
                    t_delay = MIN(t_delay, temperature::sensors[temp_sensor::CH1 + i].prot_conf.delay);
                }
            }

            disableOutputForAllTrackingChannels();

            for (int i = 0; i < CH_NUM; i++) {
                PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    trackingChannel.remoteSensingEnable(false);
                    trackingChannel.remoteProgrammingEnable(false);

                    trackingChannel.setVoltageTriggerMode(TRIGGER_MODE_FIXED);
                    trackingChannel.setCurrentTriggerMode(TRIGGER_MODE_FIXED);
                    trackingChannel.setTriggerOutputState(true);
                    trackingChannel.setTriggerOnListStop(TRIGGER_ON_LIST_STOP_OUTPUT_OFF);

                    list::resetChannelList(trackingChannel);

                    trackingChannel.setVoltage(MAX(uMin, getUMin(trackingChannel.channelAddress)));
                    trackingChannel.setVoltageLimit(MAX(voltageLimit, getUMin(trackingChannel.channelAddress)));

                    trackingChannel.setCurrent(MAX(iMin, getIMin(trackingChannel.channelAddress)));
                    trackingChannel.setCurrentLimit(MAX(currentLimit, getIMin(trackingChannel.channelAddress)));

                    trackingChannel.u.triggerLevel = uDef;
                    trackingChannel.i.triggerLevel = iDef;

                    trackingChannel.prot_conf.flags.u_state = u_state;
                    if (trackingChannel.params.features & CH_FEATURE_HW_OVP) {
                        trackingChannel.prot_conf.flags.u_type = u_type;
                    }
                    trackingChannel.prot_conf.u_level = u_level;
                    trackingChannel.prot_conf.u_delay = u_delay;

                    trackingChannel.prot_conf.flags.i_state = i_state;
                    trackingChannel.prot_conf.i_delay = i_delay;

                    trackingChannel.prot_conf.flags.p_state = p_state;
                    trackingChannel.prot_conf.p_level = p_level;
                    trackingChannel.prot_conf.p_delay = p_delay;

                    temperature::sensors[temp_sensor::CH1 + i].prot_conf.state = t_state;
                    temperature::sensors[temp_sensor::CH1 + i].prot_conf.level = t_level;
                    temperature::sensors[temp_sensor::CH1 + i].prot_conf.delay = t_delay;

                    trackingChannel.u.rampDuration = RAMP_DURATION_DEF_VALUE_U;

                    trackingChannel.i.rampDuration = RAMP_DURATION_DEF_VALUE_I;

                    trackingChannel.resetHistory();
                }
            }
        }
    }
}

CouplingType getType() {
    return g_couplingType;
}

float getTrackingValuePrecision(Unit unit, float value) {
    float precision = 0;
    for (int i = 0; i < CH_NUM; ++i) {
        PowerChannel &trackingChannel = PowerChannel::get(i);
        if (trackingChannel.flags.trackingEnabled) {
            precision = MAX(precision, trackingChannel.getValuePrecision(unit, value));
        }
    }
    return precision;
}

float roundTrackingValuePrecision(Unit unit, float value) {
    return roundPrec(value, getTrackingValuePrecision(unit, value));
}

float getPowerMinLimit(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getPowerMinLimit(subchannelIndex);
}

void syncOutputEnable() {
    if (!isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_SYNC_OUTPUT_ENABLE);
    } else {
        PowerChannel::syncOutputEnable();
    }
}

bool testOutputEnable(PowerChannel &channel, bool enable, bool &callTriggerAbort, int *err) {
    if (enable != channel.isOutputEnabled()) {
        bool triggerModeEnabled = getVoltageTriggerMode(channel.channelAddress) != TRIGGER_MODE_FIXED || getCurrentTriggerMode(channel.channelAddress) != TRIGGER_MODE_FIXED;

        if (channel.isOutputEnabled()) {
            if (calibration::isChannelCalibrating(channel)) {
                if (err) {
                    *err = SCPI_ERROR_CAL_OUTPUT_DISABLED;
                }
                return false;
            }

            if (triggerModeEnabled && !trigger::isIdle()) {
                callTriggerAbort = true;
            }
        } else {
            int powerChannelIndex;

            if (isTripped(channel.channelAddress, powerChannelIndex)) {
                if (err) {
                    *err = SCPI_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION;
                }
                return false;
            }

            if (!persist_conf::devConf.outputProtectionMeasureDisabled && isErrorInputVoltageDetectedWhenChannellIsOff(channel.channelAddress, powerChannelIndex)) {
                if (err) {
                    *err = SCPI_ERROR_EXTERNAL_VOLTAGE_ON_CH1_DETECTED + powerChannelIndex;
                }
                return false;
            }

            if (triggerModeEnabled && !trigger::isIdle()) {
                if (trigger::isInitiated()) {
                    callTriggerAbort = true;
                } else {
                    if (err) {
                        *err = SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER;
                    }
                    return false;
                }
            }
        }
    }

    return true;
}

bool outputEnable(int numChannels, uint8_t *channels, bool enable, int *err) {
    bool callTriggerAbort = false;

    for (int i = 0; i < numChannels; i++) {
        if (!testOutputEnable(PowerChannel::get(channels[i]), enable, callTriggerAbort, err)) {
            return false;
        }
    }

    if (callTriggerAbort) {
        trigger::abort();
    } else {
        for (int i = 0; i < numChannels; i++) {
            PowerChannel &channel = PowerChannel::get(channels[i]);
            outputEnableOnNextSync(channel.channelAddress, enable);
        }
        syncOutputEnable();
    }

    return true;
}

void disableOutputForAllChannels() {
    for (int i = 0; i < CH_NUM; i++) {
        PowerChannel &channel = PowerChannel::get(i);
        if (channel.isOutputEnabled()) {
            outputEnableOnNextSync(channel.channelAddress, false);
        }
    }

    syncOutputEnable();
}

void disableOutputForAllTrackingChannels() {
    for (int i = 0; i < CH_NUM; i++) {
        PowerChannel &channel = PowerChannel::get(i);
        if (channel.flags.trackingEnabled && channel.isOutputEnabled()) {
            outputEnableOnNextSync(channel.channelAddress, false);
        }
    }

    syncOutputEnable();
}

void clearOtpProtection(int sensor) {
    if ((sensor == temp_sensor::CH1 || sensor == temp_sensor::CH2) && (g_couplingType == COUPLING_TYPE_SERIES || g_couplingType == COUPLING_TYPE_PARALLEL)) {
        temperature::sensors[temp_sensor::CH1].clearProtection();
        temperature::sensors[temp_sensor::CH2].clearProtection();
    } else if (sensor >= temp_sensor::CH1 && PowerChannel::get(sensor - temp_sensor::CH1).flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                temperature::sensors[temp_sensor::CH1 + i].clearProtection();
            }
        }
    } else {
        temperature::sensors[sensor].clearProtection();
    }
}

void setOtpState(int sensor, int state) {
    if ((sensor == temp_sensor::CH1 || sensor == temp_sensor::CH2) && (g_couplingType == COUPLING_TYPE_SERIES || g_couplingType == COUPLING_TYPE_PARALLEL)) {
        temperature::sensors[temp_sensor::CH1].prot_conf.state = state ? true : false;
        temperature::sensors[temp_sensor::CH2].prot_conf.state = state ? true : false;
    } else if (sensor >= temp_sensor::CH1 && PowerChannel::get(sensor - temp_sensor::CH1).flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                temperature::sensors[temp_sensor::CH1 + i].prot_conf.state = state ? true : false;
            }
        }
    } else {
        temperature::sensors[sensor].prot_conf.state = state ? true : false;
    }
}

void setOtpLevel(int sensor, float level) {
    level = roundPrec(level, 1);

    if ((sensor == temp_sensor::CH1 || sensor == temp_sensor::CH2) && (g_couplingType == COUPLING_TYPE_SERIES || g_couplingType == COUPLING_TYPE_PARALLEL)) {
        temperature::sensors[temp_sensor::CH1].prot_conf.level = level;
        temperature::sensors[temp_sensor::CH2].prot_conf.level = level;
    } else if (sensor >= temp_sensor::CH1 && PowerChannel::get(sensor - temp_sensor::CH1).flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                temperature::sensors[temp_sensor::CH1 + i].prot_conf.level = level;
            }
        }
    } else {
        temperature::sensors[sensor].prot_conf.level = level;
    }
}

void setOtpDelay(int sensor, float delay) {
    delay = roundPrec(delay, 0.001f);

    if ((sensor == temp_sensor::CH1 || sensor == temp_sensor::CH2) && (g_couplingType == COUPLING_TYPE_SERIES || g_couplingType == COUPLING_TYPE_PARALLEL)) {
        temperature::sensors[temp_sensor::CH1].prot_conf.delay = delay;
        temperature::sensors[temp_sensor::CH2].prot_conf.delay = delay;
    } else if (sensor >= temp_sensor::CH1 && PowerChannel::get(sensor - temp_sensor::CH1).flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                temperature::sensors[temp_sensor::CH1 + i].prot_conf.delay = delay;
            }
        }
    } else {
        temperature::sensors[sensor].prot_conf.delay = delay;
    }
}

float *getDwellList(ChannelAddress channelAddress, uint16_t *listLength) {
    return list::getDwellList(*PowerChannel::getBySlotIndex(channelAddress), listLength);
}

float *getVoltageList(ChannelAddress channelAddress, uint16_t *listLength) {
    return list::getVoltageList(*PowerChannel::getBySlotIndex(channelAddress), listLength);
}

float *getCurrentList(ChannelAddress channelAddress, uint16_t *listLength) {
    return list::getCurrentList(*PowerChannel::getBySlotIndex(channelAddress), listLength);
}

uint16_t getListCount(ChannelAddress channelAddress) {
    return list::getListCount(*PowerChannel::getBySlotIndex(channelAddress));
}

bool isListEmpty(ChannelAddress channelAddress) {
    return list::isListEmpty(*PowerChannel::getBySlotIndex(channelAddress));
}

bool areListLengthsEquivalent(ChannelAddress channelAddress) {
    return list::areListLengthsEquivalent(*PowerChannel::getBySlotIndex(channelAddress));
}

bool areVoltageAndDwellListLengthsEquivalent(ChannelAddress channelAddress) {
    return list::areVoltageAndDwellListLengthsEquivalent(*PowerChannel::getBySlotIndex(channelAddress));
}

bool areCurrentAndDwellListLengthsEquivalent(ChannelAddress channelAddress) {
    return list::areCurrentAndDwellListLengthsEquivalent(*PowerChannel::getBySlotIndex(channelAddress));
}

bool areVoltageAndCurrentListLengthsEquivalent(ChannelAddress channelAddress) {
    return list::areVoltageAndCurrentListLengthsEquivalent(*PowerChannel::getBySlotIndex(channelAddress));
}

void resetChannelList(ChannelAddress channelAddress) {
    list::resetChannelList(*PowerChannel::getBySlotIndex(channelAddress));
}

void executionStartList(ChannelAddress channelAddress) {
    list::executionStart(*PowerChannel::getBySlotIndex(channelAddress));
}

int maxListsSize(ChannelAddress channelAddress) {
    return list::maxListsSize(*PowerChannel::getBySlotIndex(channelAddress));
}

bool setListValue(ChannelAddress channelAddress, int16_t it, int *err) {
    return list::setListValue(*PowerChannel::getBySlotIndex(channelAddress), it, err);
}

bool isListActive(ChannelAddress channelAddress) {
    return list::isActive(*PowerChannel::getBySlotIndex(channelAddress));
}

bool getCurrentDwellTime(ChannelAddress channelAddress, int32_t &remaining, uint32_t &total) {
    return list::getCurrentDwellTime(*PowerChannel::getBySlotIndex(channelAddress), remaining, total);
}

const char *copyChannelToChannel(int srcChannelIndex, int dstChannelIndex) {
    PowerChannel &srcChannel = PowerChannel::get(srcChannelIndex);
    PowerChannel &dstChannel = PowerChannel::get(dstChannelIndex);

    float voltageLimit;
    if (srcChannel.u.limit < channel_dispatcher::getUMaxLimit(dstChannel.channelAddress)) {
        voltageLimit = srcChannel.u.limit;
    } else {
        voltageLimit = channel_dispatcher::getUMaxLimit(dstChannel.channelAddress);
    }

    float currentLimit;
    if (srcChannel.i.limit < channel_dispatcher::getIMaxLimit(dstChannel.channelAddress)) {
        currentLimit = srcChannel.i.limit;
    } else {
        currentLimit = channel_dispatcher::getIMaxLimit(dstChannel.channelAddress);
    }

    float powerLimit;
    if (srcChannel.p_limit < channel_dispatcher::getPowerMaxLimit(dstChannel.channelAddress)) {
        powerLimit = srcChannel.p_limit;
    } else {
        powerLimit = channel_dispatcher::getPowerMaxLimit(dstChannel.channelAddress);
    }

    if (srcChannel.getUSet() > voltageLimit) {
        return "Voltage overflow.";
    }

    if (srcChannel.getISet() > currentLimit) {
        return "Current overflow.";
    }

    if (srcChannel.getUSet() * srcChannel.getISet() > powerLimit) {
        return "Power overflow.";
    }

    if (
        srcChannel.flags.rprogEnabled &&
        (dstChannel.params.features & CH_FEATURE_RPROG) &&
        (
            dstChannel.flags.trackingEnabled || 
            (dstChannel.powerChannelIndex < 2 && (g_couplingType == COUPLING_TYPE_SERIES || g_couplingType == COUPLING_TYPE_PARALLEL))
        )
    ) {
        return "Can not enable remote programming.";
    }

    uint16_t dwellListLength;
    float *dwellList = list::getDwellList(srcChannel, &dwellListLength);

    uint16_t voltageListLength;
    float *voltageList = list::getVoltageList(srcChannel, &voltageListLength);

    for (int i = 0; i < voltageListLength; i++) {
        if (voltageList[i] > channel_dispatcher::getUMaxLimit(dstChannel.channelAddress)) {
            return "Voltage list value overflow.";
        }
    }

    uint16_t currentListLength;
    float *currentList = list::getCurrentList(srcChannel, &currentListLength);

    for (int i = 0; i < currentListLength; i++) {
        if (currentList[i] > channel_dispatcher::getIMaxLimit(dstChannel.channelAddress)) {
            return "Current list value overflow.";
        }
    }

    if (!isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_COPY_CHANNEL_TO_CHANNEL, (srcChannelIndex << 8) | dstChannelIndex);
        return nullptr;
    }

    channel_dispatcher::outputEnable(dstChannel.channelAddress, false, nullptr);

    channel_dispatcher::setVoltage(dstChannel.channelAddress, srcChannel.getUSet());
    channel_dispatcher::setVoltageStep(dstChannel.channelAddress, srcChannel.u.step);
    channel_dispatcher::setVoltageLimit(dstChannel.channelAddress, voltageLimit);

    channel_dispatcher::setCurrent(dstChannel.channelAddress, srcChannel.getISet());
    channel_dispatcher::setCurrentStep(dstChannel.channelAddress, srcChannel.i.step);
    channel_dispatcher::setCurrentLimit(dstChannel.channelAddress, currentLimit);

    channel_dispatcher::setPowerLimit(dstChannel.channelAddress, powerLimit);

    channel_dispatcher::setOvpParameters(dstChannel.channelAddress, srcChannel.prot_conf.flags.u_state, srcChannel.prot_conf.flags.u_type, srcChannel.prot_conf.u_level, srcChannel.prot_conf.u_delay);
    channel_dispatcher::setOcpParameters(dstChannel.channelAddress, srcChannel.prot_conf.flags.i_state, srcChannel.prot_conf.i_delay);
    channel_dispatcher::setOppParameters(dstChannel.channelAddress, srcChannel.prot_conf.flags.p_state, srcChannel.prot_conf.p_level, srcChannel.prot_conf.p_delay);

#ifdef EEZ_PLATFORM_SIMULATOR
    channel_dispatcher::setLoadEnabled(dstChannel.channelAddress, srcChannel.simulator.load_enabled);
    channel_dispatcher::setLoad(dstChannel.channelAddress, srcChannel.simulator.load);
#endif

    channel_dispatcher::remoteSensingEnable(dstChannel.channelAddress, srcChannel.flags.senseEnabled);

    if (dstChannel.params.features & CH_FEATURE_RPROG) {
        dstChannel.flags.rprogEnabled = srcChannel.flags.rprogEnabled;
    }

    channel_dispatcher::setDisplayViewSettings(dstChannel.channelAddress, srcChannel.displayValues, srcChannel.ytViewRate);

    channel_dispatcher::setVoltageTriggerMode(dstChannel.channelAddress, (TriggerMode)srcChannel.flags.voltageTriggerMode);
    channel_dispatcher::setCurrentTriggerMode(dstChannel.channelAddress, (TriggerMode)srcChannel.flags.currentTriggerMode);
    channel_dispatcher::setTriggerOutputState(dstChannel.channelAddress, srcChannel.flags.triggerOutputState);
    channel_dispatcher::setTriggerOnListStop(dstChannel.channelAddress, (TriggerOnListStop)srcChannel.flags.triggerOnListStop);

    channel_dispatcher::setTriggerVoltage(dstChannel.channelAddress, srcChannel.u.triggerLevel);
    channel_dispatcher::setTriggerCurrent(dstChannel.channelAddress, srcChannel.i.triggerLevel);

    channel_dispatcher::setVoltageRampDuration(dstChannel.channelAddress, srcChannel.u.rampDuration);
    channel_dispatcher::setCurrentRampDuration(dstChannel.channelAddress, srcChannel.i.rampDuration);

    channel_dispatcher::setOutputDelayDuration(dstChannel.channelAddress, srcChannel.outputDelayDuration);

    channel_dispatcher::setListCount(dstChannel.channelAddress, list::getListCount(srcChannel));

    channel_dispatcher::setCurrentRangeSelectionMode(dstChannel.channelAddress, (CurrentRangeSelectionMode)srcChannel.flags.currentRangeSelectionMode);
    channel_dispatcher::enableAutoSelectCurrentRange(dstChannel.channelAddress, srcChannel.flags.autoSelectCurrentRange);

    channel_dispatcher::setDwellList(dstChannel.channelAddress, dwellList, dwellListLength);
    channel_dispatcher::setVoltageList(dstChannel.channelAddress, voltageList, voltageListLength);
    channel_dispatcher::setCurrentList(dstChannel.channelAddress, currentList, currentListLength);

    if (srcChannel.flags.voltageTriggerMode == TRIGGER_MODE_FUNCTION_GENERATOR) {
        function_generator::copyTo(srcChannel.channelAddress.slotIndex, srcChannel.channelAddress.subchannelIndex, dstChannel.channelAddress.slotIndex, dstChannel.channelAddress.subchannelIndex, 0);
    }

    if (srcChannel.flags.currentTriggerMode == TRIGGER_MODE_FUNCTION_GENERATOR) {
        function_generator::copyTo(srcChannel.channelAddress.slotIndex, srcChannel.channelAddress.subchannelIndex, dstChannel.channelAddress.slotIndex, dstChannel.channelAddress.subchannelIndex, 1);
    }

    return nullptr;
}

////////////////////////////////////////////////////////////////////////////////
// Direct read/write accessors for power channel state, see comment in header.
////////////////////////////////////////////////////////////////////////////////
bool isPowerChannel(ChannelAddress channelAddress) {
    return PowerChannel::getBySlotIndex(channelAddress) != nullptr;
}

bool getChannelAddressFromPowerChannelIndex(int powerChannelIndex, int &slotIndex, int &subchannelIndex) {
    if (powerChannelIndex < 0 || powerChannelIndex >= CH_NUM) {
        return false;
    }
    PowerChannel &channel = PowerChannel::get(powerChannelIndex);
    slotIndex = channel.channelAddress.slotIndex;
    subchannelIndex = channel.channelAddress.subchannelIndex;
    return true;
}


////////////////////////////////////////////////////////////////////////////////
// Implemented in the power modules (DCM220, DCM224, DCP405) but not in any other module.
////////////////////////////////////////////////////////////////////////////////

bool isTrackingAllowed(ChannelAddress channelAddress, CouplingType couplingType, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isTrackingAllowed(subchannelIndex, couplingType, err);
}

float getValuePrecision(ChannelAddress channelAddress, Unit unit, float value) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getValuePrecision(subchannelIndex, unit, value);
}

float roundChannelValue(ChannelAddress channelAddress, Unit unit, float value) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->roundChannelValue(subchannelIndex, unit, value);
}

float getUSet(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getUSet(subchannelIndex);
}

float getUMon(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getUMon(subchannelIndex);
}

float getUMonLast(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getUMonLast(subchannelIndex);
}

float getUMonDac(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getUMonDac(subchannelIndex);
}

float getUMonDacLast(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getUMonDacLast(subchannelIndex);
}

float getUMonAdc(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getUMonAdc(subchannelIndex);
}

float getIMonAdc(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getIMonAdc(subchannelIndex);
}

float getULimit(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getULimit(subchannelIndex);
}

float getUMaxLimit(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getUMaxLimit(subchannelIndex);
}

float getUMin(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getUMin(subchannelIndex);
}

float getUDef(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getUDef(subchannelIndex);
}

float getUMax(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getUMax(subchannelIndex);
}

float getUMaxOvpLimit(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getUMaxOvpLimit(subchannelIndex);
}

float getUMaxOvpLevel(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getUMaxOvpLevel(subchannelIndex);
}

float getUProtectionLevel(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getUProtectionLevel(subchannelIndex);
}

static float g_setVoltageValues[CH_MAX];
void setVoltageInPsuThread(int powerChannelIndex) {
    PowerChannel &channel = PowerChannel::get(powerChannelIndex);
    g_slots[channel.channelAddress.slotIndex]->setVoltageEx(channel.channelAddress.subchannelIndex, g_setVoltageValues[powerChannelIndex]);
}

void setVoltage(ChannelAddress channelAddress, float voltage) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel && !isPsuThread()) {
        g_setVoltageValues[channel->powerChannelIndex] = voltage;
        sendMessageToPsu(PSU_MESSAGE_SET_VOLTAGE, channel->powerChannelIndex);
        return;
    }
    g_slots[slotIndex]->setVoltageEx(subchannelIndex, voltage);
}

void setVoltageStep(ChannelAddress channelAddress, float voltageStep) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setVoltageStep(subchannelIndex, voltageStep);
}

static float g_setVoltageLimitValues[CH_MAX];
void setVoltageLimitInPsuThread(int powerChannelIndex) {
    PowerChannel &channel = PowerChannel::get(powerChannelIndex);
    g_slots[channel.channelAddress.slotIndex]->setVoltageLimit(channel.channelAddress.subchannelIndex, g_setVoltageLimitValues[powerChannelIndex]);
}

void setVoltageLimit(ChannelAddress channelAddress, float limit) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel && !isPsuThread()) {
        g_setVoltageLimitValues[channel->powerChannelIndex] = limit;
        sendMessageToPsu(PSU_MESSAGE_SET_VOLTAGE_LIMIT, channel->powerChannelIndex);
        return;
    }
    g_slots[slotIndex]->setVoltageLimit(subchannelIndex, limit);
}

void setOvpParameters(ChannelAddress channelAddress, int state, int type, float level, float delay) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setOvpParameters(subchannelIndex, state, type, level, delay);
}

void setOvpState(ChannelAddress channelAddress, int state) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setOvpState(subchannelIndex, state);
}

void setOvpType(ChannelAddress channelAddress, int type) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setOvpType(subchannelIndex, type);
}

void setOvpLevel(ChannelAddress channelAddress, float level) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setOvpLevel(subchannelIndex, level);
}

void setOvpDelay(ChannelAddress channelAddress, float delay) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setOvpDelay(subchannelIndex, delay);
}

float getISet(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getISet(subchannelIndex);
}

float getIMon(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getIMon(subchannelIndex);
}

float getIMonLast(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getIMonLast(subchannelIndex);
}

float getIMonDac(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getIMonDac(subchannelIndex);
}

float getILimit(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getILimit(subchannelIndex);
}

float getIMaxLimit(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getIMaxLimit(subchannelIndex);
}

float getIMin(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getIMin(subchannelIndex);
}

float getIDef(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getIDef(subchannelIndex);
}

float getIMax(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getIMax(subchannelIndex);
}

static float g_setCurrentValues[CH_MAX];
void setCurrentInPsuThread(int powerChannelIndex) {
    PowerChannel &channel = PowerChannel::get(powerChannelIndex);
    g_slots[channel.channelAddress.slotIndex]->setCurrentEx(channel.channelAddress.subchannelIndex, g_setCurrentValues[powerChannelIndex]);
}

void setCurrent(ChannelAddress channelAddress, float current) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel && !isPsuThread()) {
        g_setCurrentValues[channel->powerChannelIndex] = current;
        sendMessageToPsu(PSU_MESSAGE_SET_CURRENT, channel->powerChannelIndex);
        return;
    }
    g_slots[slotIndex]->setCurrentEx(subchannelIndex, current);
}

void setCurrentStep(ChannelAddress channelAddress, float currentStep) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setCurrentStep(subchannelIndex, currentStep);
}

static float g_setCurrentLimitValues[CH_MAX];
void setCurrentLimitInPsuThread(int powerChannelIndex) {
    PowerChannel &channel = PowerChannel::get(powerChannelIndex);
    g_slots[channel.channelAddress.slotIndex]->setCurrentLimit(channel.channelAddress.subchannelIndex, g_setCurrentLimitValues[powerChannelIndex]);
}

void setCurrentLimit(ChannelAddress channelAddress, float limit) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel && !isPsuThread()) {
        g_setCurrentLimitValues[channel->powerChannelIndex] = limit;
        sendMessageToPsu(PSU_MESSAGE_SET_CURRENT_LIMIT, channel->powerChannelIndex);
        return;
    }
    g_slots[slotIndex]->setCurrentLimit(subchannelIndex, limit);
}

void setOcpParameters(ChannelAddress channelAddress, int state, float delay) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setOcpParameters(subchannelIndex, state, delay);
}

void setOcpState(ChannelAddress channelAddress, int state) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setOcpState(subchannelIndex, state);
}

void setOcpDelay(ChannelAddress channelAddress, float delay) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setOcpDelay(subchannelIndex, delay);
}

float getPowerLimit(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getPowerLimit(subchannelIndex);
}

float getPowerMaxLimit(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getPowerMaxLimit(subchannelIndex);
}

float getPowerDefaultLimit(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getPowerDefaultLimit(subchannelIndex);
}

float getPowerProtectionLevel(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getPowerProtectionLevel(subchannelIndex);
}

void setPowerLimit(ChannelAddress channelAddress, float limit) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setPowerLimit(subchannelIndex, limit);
}

float getOppLevel(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getOppLevel(subchannelIndex);
}

float getOppMinLevel(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getOppMinLevel(subchannelIndex);
}

float getOppMaxLevel(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getOppMaxLevel(subchannelIndex);
}

float getOppDefaultLevel(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getOppDefaultLevel(subchannelIndex);
}

void setOppParameters(ChannelAddress channelAddress, int state, float level, float delay) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setOppParameters(subchannelIndex, state, level, delay);
}

void setOppState(ChannelAddress channelAddress, int state) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setOppState(subchannelIndex, state);
}

void setOppLevel(ChannelAddress channelAddress, float level) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setOppLevel(subchannelIndex, level);
}

void setOppDelay(ChannelAddress channelAddress, float delay) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setOppDelay(subchannelIndex, delay);
}

void setVoltageRampDuration(ChannelAddress channelAddress, float duration) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setVoltageRampDuration(subchannelIndex, duration);
}

void setCurrentRampDuration(ChannelAddress channelAddress, float duration) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setCurrentRampDuration(subchannelIndex, duration);
}

void setOutputDelayDuration(ChannelAddress channelAddress, float duration) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setOutputDelayDuration(subchannelIndex, duration);
}

void outputEnableOnNextSync(ChannelAddress channelAddress, bool enable) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->outputEnableOnNextSync(subchannelIndex, enable);
}

void calibrationEnable(ChannelAddress channelAddress, bool enable) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel && !isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_CALIBRATION_ENABLE, (channel->powerChannelIndex << 8) | (enable ? 1 : 0));
        return;
    }
    g_slots[slotIndex]->calibrationEnable(subchannelIndex, enable);
}

void remoteSensingEnable(ChannelAddress channelAddress, bool enable) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel && !isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_REMOTE_SENSING_EANBLE, (channel->powerChannelIndex << 8) | (enable ? 1 : 0));
        return;
    }
    g_slots[slotIndex]->remoteSensingEnable(subchannelIndex, enable);
}

void remoteProgrammingEnable(ChannelAddress channelAddress, bool enable) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->remoteProgrammingEnable(subchannelIndex, enable);
}

bool isTripped(ChannelAddress channelAddress, int &powerChannelIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isTripped(subchannelIndex, powerChannelIndex);
}

bool isSignificantInputVoltageDetectedWhenChannellIsOff(ChannelAddress channelAddress, int &powerChannelIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isSignificantInputVoltageDetectedWhenChannellIsOff(subchannelIndex, powerChannelIndex);
}

bool isErrorInputVoltageDetectedWhenChannellIsOff(ChannelAddress channelAddress, int &powerChannelIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isErrorInputVoltageDetectedWhenChannellIsOff(subchannelIndex, powerChannelIndex);
}

void clearProtection(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->clearProtection(subchannelIndex);
}

void clearOvpProtection(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->clearOvpProtection(subchannelIndex);
}

void clearOcpProtection(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->clearOcpProtection(subchannelIndex);
}

void clearOppProtection(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->clearOppProtection(subchannelIndex);
}

void clearOtpProtection(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->clearOtpProtection(subchannelIndex);
}

void disableProtection(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->disableProtection(subchannelIndex);
}

bool isOvpTripped(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isOvpTripped(subchannelIndex);
}

bool isOcpTripped(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isOcpTripped(subchannelIndex);
}

bool isOppTripped(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isOppTripped(subchannelIndex);
}

bool isOtpTripped(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isOtpTripped(subchannelIndex);
}

void setOtpParameters(ChannelAddress channelAddress, int state, float level, float delay) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setOtpParameters(subchannelIndex, state, level, delay);
}

void setDisplayViewSettings(ChannelAddress channelAddress, DisplayValue *displayValues, float ytViewRate) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setDisplayViewSettings(subchannelIndex, displayValues, ytViewRate);
}

TriggerMode getVoltageTriggerMode(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getVoltageTriggerMode(subchannelIndex);
}

void setVoltageTriggerMode(ChannelAddress channelAddress, TriggerMode mode) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setVoltageTriggerMode(subchannelIndex, mode);
}

TriggerMode getCurrentTriggerMode(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCurrentTriggerMode(subchannelIndex);
}

void setCurrentTriggerMode(ChannelAddress channelAddress, TriggerMode mode) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setCurrentTriggerMode(subchannelIndex, mode);
}

bool getTriggerOutputState(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getTriggerOutputState(subchannelIndex);
}

void setTriggerOutputState(ChannelAddress channelAddress, bool enable) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setTriggerOutputState(subchannelIndex, enable);
}

TriggerOnListStop getTriggerOnListStop(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return (TriggerOnListStop)g_slots[slotIndex]->getTriggerOnListStop(subchannelIndex);
}

void setTriggerOnListStop(ChannelAddress channelAddress, TriggerOnListStop value) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setTriggerOnListStop(subchannelIndex, value);
}

float getTriggerVoltage(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getTriggerVoltage(subchannelIndex);
}

void setTriggerVoltage(ChannelAddress channelAddress, float value) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setTriggerVoltage(subchannelIndex, value);
}

float getTriggerCurrent(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getTriggerCurrent(subchannelIndex);
}

void setTriggerCurrent(ChannelAddress channelAddress, float value) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setTriggerCurrent(subchannelIndex, value);
}

void setDwellList(ChannelAddress channelAddress, float *list, uint16_t listLength) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setDwellList(subchannelIndex, list, listLength);
}

void setVoltageList(ChannelAddress channelAddress, float *list, uint16_t listLength) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setVoltageList(subchannelIndex, list, listLength);
}

void setCurrentList(ChannelAddress channelAddress, float *list, uint16_t listLength) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setCurrentList(subchannelIndex, list, listLength);
}

void setListCount(ChannelAddress channelAddress, uint16_t value) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setListCount(subchannelIndex, value);
}

void setCurrentRangeSelectionMode(ChannelAddress channelAddress, CurrentRangeSelectionMode mode) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel && !isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_SET_CURRENT_RANGE_SELECTION_MODE, (channel->powerChannelIndex << 8) | mode);
        return;
    }
    g_slots[slotIndex]->setCurrentRangeSelectionMode(subchannelIndex, mode);
}

void enableAutoSelectCurrentRange(ChannelAddress channelAddress, bool enable) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->enableAutoSelectCurrentRange(subchannelIndex, enable);
}

bool getSourcePwmState(ChannelAddress channelAddress, bool &enabled, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getSourcePwmState(subchannelIndex, enabled, err);
}

bool setSourcePwmState(ChannelAddress channelAddress, bool enabled, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
	return g_slots[slotIndex]->setSourcePwmState(subchannelIndex, enabled, err);
}

int getPowerChannelIndex(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getPowerChannelIndex(subchannelIndex);
}

const ChannelParams *getChannelParams(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return (const ChannelParams *)g_slots[slotIndex]->getChannelParams(subchannelIndex);
}

bool isRemoteProgrammingEnabled(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isRemoteProgrammingEnabled(subchannelIndex);
}

bool isRemoteSensingEnabled(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isRemoteSensingEnabled(subchannelIndex);
}

bool isCalibrationEnabled(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isCalibrationEnabled(subchannelIndex);
}

bool isCalibrationExists(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isCalibrationExists(subchannelIndex);
}

bool isTrackingEnabled(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isTrackingEnabled(subchannelIndex);
}

bool isTestFailed(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isTestFailed(subchannelIndex);
}

bool isChannelOk(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isChannelOk(subchannelIndex);
}

bool isChannelTripped(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isChannelTripped(subchannelIndex);
}

bool isPowerOk(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isPowerOk(subchannelIndex);
}

bool hasSupportForCurrentDualRange(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->hasSupportForCurrentDualRange(subchannelIndex);
}

float getLowRangeMaxCurrent(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getLowRangeMaxCurrent(subchannelIndex);
}

float getHighRangeMaxCurrent(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getHighRangeMaxCurrent(subchannelIndex);
}

bool isAutoSelectCurrentRangeEnabled(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isAutoSelectCurrentRangeEnabled(subchannelIndex);
}

CurrentRangeSelectionMode getCurrentRangeSelectionMode(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return (CurrentRangeSelectionMode)g_slots[slotIndex]->getCurrentRangeSelectionMode(subchannelIndex);
}

uint8_t getCurrentCurrentRange(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCurrentCurrentRange(subchannelIndex);
}

float getDualRangeMax(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDualRangeMax(subchannelIndex);
}

void setCurrentRange(ChannelAddress channelAddress, uint8_t currentRange) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setCurrentRange(subchannelIndex, currentRange);
}

bool isVoltageWithinRange(ChannelAddress channelAddress, float u) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isVoltageWithinRange(subchannelIndex, u);
}

bool isVoltageLimitExceeded(ChannelAddress channelAddress, float u) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isVoltageLimitExceeded(subchannelIndex, u);
}

bool isCurrentWithinRange(ChannelAddress channelAddress, float i) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isCurrentWithinRange(subchannelIndex, i);
}

bool isCurrentLimitExceeded(ChannelAddress channelAddress, float i) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isCurrentLimitExceeded(subchannelIndex, i);
}

bool isPowerLimitExceeded(ChannelAddress channelAddress, float u, float i, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isPowerLimitExceeded(subchannelIndex, u, i, err);
}

bool isMaxCurrentLimited(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isMaxCurrentLimited(subchannelIndex);
}

MaxCurrentLimitCause getMaxCurrentLimitCause(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return (MaxCurrentLimitCause)g_slots[slotIndex]->getMaxCurrentLimitCause(subchannelIndex);
}

const PowerChannel::Value *getUValue(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return (const PowerChannel::Value *)g_slots[slotIndex]->getUValue(subchannelIndex);
}

const PowerChannel::Value *getIValue(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return (const PowerChannel::Value *)g_slots[slotIndex]->getIValue(subchannelIndex);
}

float getCurrentLimit(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCurrentLimit(subchannelIndex);
}

float getVoltageStep(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getVoltageStep(subchannelIndex);
}

float getCurrentStep(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCurrentStep(subchannelIndex);
}

void setVoltageStepRaw(ChannelAddress channelAddress, float step) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setVoltageStepRaw(subchannelIndex, step);
}

void setCurrentStepRaw(ChannelAddress channelAddress, float step) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setCurrentStepRaw(subchannelIndex, step);
}

float getVoltageRampDuration(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getVoltageRampDuration(subchannelIndex);
}

float getCurrentRampDuration(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCurrentRampDuration(subchannelIndex);
}

float getOutputDelayDuration(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getOutputDelayDuration(subchannelIndex);
}

ChannelMode getMode(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return (ChannelMode)g_slots[slotIndex]->getMode(subchannelIndex);
}

const char *getModeStr(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getModeStr(subchannelIndex);
}

int getAdvancedOptionsPageId(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getAdvancedOptionsPageId(subchannelIndex);
}

int getOvpState(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getOvpState(subchannelIndex);
}

int getOvpType(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getOvpType(subchannelIndex);
}

float getOvpDelay(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getOvpDelay(subchannelIndex);
}

int getOcpState(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getOcpState(subchannelIndex);
}

float getOcpDelay(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getOcpDelay(subchannelIndex);
}

int getOppState(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getOppState(subchannelIndex);
}

float getOppDelay(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getOppDelay(subchannelIndex);
}

void getDisplayValues(ChannelAddress channelAddress, DisplayValue outDisplayValues[2]) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->getDisplayValues(subchannelIndex, outDisplayValues);
}

float getDisplayValueRange(ChannelAddress channelAddress, int displayValueIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDisplayValueRange(subchannelIndex, displayValueIndex);
}

float getDisplayValueMaxRange(ChannelAddress channelAddress, int displayValueIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDisplayValueMaxRange(subchannelIndex, displayValueIndex);
}

float getYtViewRate(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getYtViewRate(subchannelIndex);
}

uint8_t getChannelColor(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getChannelColor(subchannelIndex);
}

eez_err_t setChannelColor(ChannelAddress channelAddress, uint8_t color) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setChannelColor(subchannelIndex, color);
}

void getPowerStepValues(ChannelAddress channelAddress, StepValues *stepValues) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->getPowerStepValues(subchannelIndex, stepValues);
}

void setPowerEncoderMode(ChannelAddress channelAddress, EncoderMode encoderMode) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setPowerEncoderMode(subchannelIndex, encoderMode);
}

void resetChannelHistory(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->resetChannelHistory(subchannelIndex);
}

uint32_t getCurrentHistoryValuePosition(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCurrentHistoryValuePosition(subchannelIndex);
}

void setChannelOperBits(ChannelAddress channelAddress, int bitMask, bool on) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setChannelOperBits(subchannelIndex, bitMask, on);
}

void setChannelQuesBits(ChannelAddress channelAddress, int bitMask, bool on) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setChannelQuesBits(subchannelIndex, bitMask, on);
}

#ifdef EEZ_PLATFORM_SIMULATOR
bool getLoadEnabled(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getLoadEnabled(subchannelIndex);
}
void setLoadEnabled(ChannelAddress channelAddress, bool state) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setLoadEnabled(subchannelIndex, state);
}
float getLoad(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getLoad(subchannelIndex);
}
void setLoad(ChannelAddress channelAddress, float load) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setLoad(subchannelIndex, load);
}
float getVoltProgExt(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getVoltProgExt(subchannelIndex);
}
void setVoltProgExt(ChannelAddress channelAddress, float value) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->setVoltProgExt(subchannelIndex, value);
}
#endif

void dumpDebugVariables(ChannelAddress channelAddress, scpi_t *context) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->dumpDebugVariables(subchannelIndex, context);
}


////////////////////////////////////////////////////////////////////////////////
// Implemented only by MIO168.
////////////////////////////////////////////////////////////////////////////////

bool getDigitalInputData(ChannelAddress channelAddress, uint8_t &data, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDigitalInputData(subchannelIndex, data, err);
}

#ifdef EEZ_PLATFORM_SIMULATOR
bool setDigitalInputData(ChannelAddress channelAddress, uint8_t data, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setDigitalInputData(subchannelIndex, data, err);
}
#endif

bool getDigitalInputRange(ChannelAddress channelAddress, uint8_t pin, uint8_t &range, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDigitalInputRange(subchannelIndex, pin, range, err);
}

bool setDigitalInputRange(ChannelAddress channelAddress, uint8_t pin, uint8_t range, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setDigitalInputRange(subchannelIndex, pin, range, err);
}

bool getDigitalInputSpeed(ChannelAddress channelAddress, uint8_t pin, uint8_t &speed, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDigitalInputSpeed(subchannelIndex, pin, speed, err);
}

bool setDigitalInputSpeed(ChannelAddress channelAddress, uint8_t pin, uint8_t speed, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setDigitalInputSpeed(subchannelIndex, pin, speed, err);
}

bool getDigitalOutputData(ChannelAddress channelAddress, uint8_t &data, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDigitalOutputData(subchannelIndex, data, err);
}

bool setDigitalOutputData(ChannelAddress channelAddress, uint8_t data, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setDigitalOutputData(subchannelIndex, data, err);
}

bool getSourceMode(ChannelAddress channelAddress, SourceMode &mode, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getSourceMode(subchannelIndex, mode, err);
}

bool setSourceMode(ChannelAddress channelAddress, SourceMode mode, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setSourceMode(subchannelIndex, mode, err);
}

bool getSourceCurrentRange(ChannelAddress channelAddress, uint8_t &range, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getSourceCurrentRange(subchannelIndex, range, err);
}

bool setSourceCurrentRange(ChannelAddress channelAddress, uint8_t range, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setSourceCurrentRange(subchannelIndex, range, err);
}

bool getSourceVoltageRange(ChannelAddress channelAddress, uint8_t &range, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getSourceVoltageRange(subchannelIndex, range, err);
}

bool setSourceVoltageRange(ChannelAddress channelAddress, uint8_t range, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setSourceVoltageRange(subchannelIndex, range, err);
}

bool getMeasureMode(ChannelAddress channelAddress, MeasureMode &mode, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getMeasureMode(subchannelIndex, mode, err);
}

bool setMeasureMode(ChannelAddress channelAddress, MeasureMode mode, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setMeasureMode(subchannelIndex, mode, err);
}

bool getMeasureCurrentRange(ChannelAddress channelAddress, uint8_t &range, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getMeasureCurrentRange(subchannelIndex, range, err);
}

bool setMeasureCurrentRange(ChannelAddress channelAddress, uint8_t range, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setMeasureCurrentRange(subchannelIndex, range, err);
}

bool getMeasureVoltageRange(ChannelAddress channelAddress, uint8_t &range, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getMeasureVoltageRange(subchannelIndex, range, err);
}

bool setMeasureVoltageRange(ChannelAddress channelAddress, uint8_t range, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setMeasureVoltageRange(subchannelIndex, range, err);
}

bool getMeasureNPLC(ChannelAddress channelAddress, float &nplc, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getMeasureNPLC(subchannelIndex, nplc, err);
}

bool setMeasureNPLC(ChannelAddress channelAddress, float nplc, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setMeasureNPLC(subchannelIndex, nplc, err);
}

bool getMeasureAperture(ChannelAddress channelAddress, float &aperture, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getMeasureAperture(subchannelIndex, aperture, err);
}

bool setMeasureAperture(ChannelAddress channelAddress, float aperture, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setMeasureAperture(subchannelIndex, aperture, err);
}

bool getCurrent(ChannelAddress channelAddress, float &value, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCurrent(subchannelIndex, value, err);
}

bool setCurrent(ChannelAddress channelAddress, float value, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setCurrent(subchannelIndex, value, err);
}

void getCurrentStepValues(ChannelAddress channelAddress, StepValues *stepValues, bool calibrationMode) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel) {
        channel->getCurrentStepValues(stepValues, calibrationMode);
    } else {
        g_slots[slotIndex]->getCurrentStepValues(subchannelIndex, stepValues, calibrationMode);
    }
}

void setCurrentEncoderMode(ChannelAddress channelAddress, EncoderMode encoderMode) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel) {
        channel->setCurrentEncoderMode(encoderMode);
    } else {
        g_slots[slotIndex]->setCurrentEncoderMode(subchannelIndex, encoderMode);
    }
}

float getCurrentResolution(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel) {
        return channel->getCurrentResolution(NAN);
    } else {
        return g_slots[slotIndex]->getCurrentResolution(subchannelIndex);
    }
}

float getCurrentMinValue(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCurrentMinValue(subchannelIndex);
}

float getCurrentMaxValue(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCurrentMaxValue(subchannelIndex);
}

bool getMeasuredVoltage(ChannelAddress channelAddress, float &value, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel) {
        value = getUMonLast(channelAddress);
        return true;
    } else {
        return g_slots[slotIndex]->getMeasuredVoltage(subchannelIndex, value, err);
    }
}

bool getMeasuredCurrent(ChannelAddress channelAddress, float &value, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel) {
        value = getIMonLast(channelAddress);
        return true;
    } else {
        return g_slots[slotIndex]->getMeasuredCurrent(subchannelIndex, value, err);
    }
}


////////////////////////////////////////////////////////////////////////////////
// Implemented only by MUX14D.
////////////////////////////////////////////////////////////////////////////////


////////////////////////////////////////////////////////////////////////////////
// Implemented only by PREL6.
////////////////////////////////////////////////////////////////////////////////


////////////////////////////////////////////////////////////////////////////////
// Implemented only by SMX46.
////////////////////////////////////////////////////////////////////////////////


////////////////////////////////////////////////////////////////////////////////
// Implemented in multiple modules. The specific modules are noted at the end of each function signature.
////////////////////////////////////////////////////////////////////////////////

bool outputEnable(ChannelAddress channelAddress, bool enable, int *err) {  // DCM220, DCM224, DCP405 and MIO168
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->outputEnable(subchannelIndex, enable, err);
}

int getNumFunctionGeneratorResources(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getNumFunctionGeneratorResources(subchannelIndex);
}

bool getTriggerMode(ChannelAddress channelAddress, int resourceIndex, TriggerMode &mode, int *err) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getFunctionGeneratorResourceTriggerMode(subchannelIndex, resourceIndex, mode, err);
}

bool setTriggerMode(ChannelAddress channelAddress, int resourceIndex, TriggerMode mode, int *err) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setFunctionGeneratorResourceTriggerMode(subchannelIndex, resourceIndex, mode, err);
}

bool routeOpen(ChannelList channelList, int *err) {  // MUX14D, PREL6 and SMX46
    int slotIndex = channelList.channels[0].slotIndex;

    for (int i = 1; i < channelList.numChannels; i++) {
        if (channelList.channels[i].slotIndex != channelList.channels[0].slotIndex) {
            if (err) {
                *err = SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
            }
            return false;
        }
    }

    return g_slots[slotIndex]->routeOpen(channelList, err);
}

bool routeClose(ChannelList channelList, int *err) {  // MUX14D, PREL6 and SMX46
    int slotIndex = channelList.channels[0].slotIndex;

    for (int i = 1; i < channelList.numChannels; i++) {
        if (channelList.channels[i].slotIndex != slotIndex) {
            if (err) {
                *err = SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
            }
            return false;
        }
    }

    return g_slots[slotIndex]->routeClose(channelList, err);
}

bool routeCloseExclusive(ChannelList channelList, int *err) {  // MUX14D and PREL6
    int slotIndex = channelList.channels[0].slotIndex;

    for (int i = 1; i < channelList.numChannels; i++) {
        if (channelList.channels[i].slotIndex != slotIndex) {
            if (err) {
                *err = SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
            }
            return false;
        }
    }

    return g_slots[slotIndex]->routeCloseExclusive(channelList, err);
}

bool getVoltage(ChannelAddress channelAddress, float &value, int *err) {  // MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getVoltage(subchannelIndex, value, err);
}

bool setVoltage(ChannelAddress channelAddress, float value, int *err) {  // MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setVoltage(subchannelIndex, value, err);
}

void getVoltageStepValues(ChannelAddress channelAddress, StepValues *stepValues, bool calibrationMode) {  // MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel) {
        channel->getVoltageStepValues(stepValues, calibrationMode);
    } else {
        g_slots[slotIndex]->getVoltageStepValues(subchannelIndex, stepValues, calibrationMode);
    }
}

void setVoltageEncoderMode(ChannelAddress channelAddress, EncoderMode encoderMode) {  // MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel) {
        channel->setVoltageEncoderMode(encoderMode);
    } else {
        g_slots[slotIndex]->setVoltageEncoderMode(subchannelIndex, encoderMode);
    }
}

float getVoltageResolution(ChannelAddress channelAddress) {  // MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(channelAddress);
    if (channel) {
        return channel->getVoltageResolution();
    } else {
        return g_slots[slotIndex]->getVoltageResolution(subchannelIndex);
    }
}

float getVoltageMinValue(ChannelAddress channelAddress) {  // MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getVoltageMinValue(subchannelIndex);
}

float getVoltageMaxValue(ChannelAddress channelAddress) {  // MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getVoltageMaxValue(subchannelIndex);
}

bool getSourcePwmFrequency(ChannelAddress channelAddress, float &frequency, int *err) {  // DCM224 and MIO168
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
	return g_slots[slotIndex]->getSourcePwmFrequency(subchannelIndex, frequency, err);
}

bool setSourcePwmFrequency(ChannelAddress channelAddress, float frequency, int *err) {  // DCM224 and MIO168
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
	return g_slots[slotIndex]->setSourcePwmFrequency(subchannelIndex, frequency, err);
}

bool getSourcePwmDuty(ChannelAddress channelAddress, float &duty, int *err) {  // DCM224 and MIO168
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
	return g_slots[slotIndex]->getSourcePwmDuty(subchannelIndex, duty, err);
}

bool setSourcePwmDuty(ChannelAddress channelAddress, float duty, int *err) {  // DCM224 and MIO168
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
	return g_slots[slotIndex]->setSourcePwmDuty(subchannelIndex, duty, err);
}

bool isOutputEnabled(ChannelAddress channelAddress) {  // DCM220, DCM224, DCP405 and MIO168
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isOutputEnabled(subchannelIndex);
}

bool isOutputEnabled(ChannelAddress channelAddress, bool &enabled, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isOutputEnabled(subchannelIndex, enabled, err);
}

bool isVoltageCalibrationExists(ChannelAddress channelAddress) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isVoltageCalibrationExists(subchannelIndex);
}

bool isCurrentCalibrationExists(ChannelAddress channelAddress) {  // general existence check (no current range)
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isCurrentCalibrationExists(subchannelIndex);
}

bool isCurrentCalibrationExists(ChannelAddress channelAddress, uint8_t currentRange) {  // DCM220, DCM224, DCP405 and MIO168
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isCurrentCalibrationExists(subchannelIndex, currentRange);
}

const char *getChannelLabel(ChannelAddress channelAddress) {  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getChannelLabel(subchannelIndex);
}

const char *getDefaultChannelLabel(ChannelAddress channelAddress) {  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDefaultChannelLabel(subchannelIndex);
}

const char *getChannelLabelOrDefault(ChannelAddress channelAddress) {  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    const char *label = g_slots[slotIndex]->getChannelLabel(subchannelIndex);
    return (label && *label) ? label : g_slots[slotIndex]->getDefaultChannelLabel(subchannelIndex);
}

eez_err_t setChannelLabel(ChannelAddress channelAddress, const char *label, int length) {  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setChannelLabel(subchannelIndex, label, length);
}

bool getCalibrationConfiguration(ChannelAddress channelAddress, CalibrationConfiguration &calConf, int *err) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCalibrationConfiguration(subchannelIndex, calConf, err);
}

bool setCalibrationConfiguration(ChannelAddress channelAddress, const CalibrationConfiguration &calConf, int *err) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setCalibrationConfiguration(subchannelIndex, calConf, err);
}

bool getCalibrationRemark(ChannelAddress channelAddress, const char *&remark, int *err) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCalibrationRemark(subchannelIndex, remark, err);
}

bool getCalibrationDate(ChannelAddress channelAddress, uint32_t &date, int *err) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCalibrationDate(subchannelIndex, date, err);
}

bool isMicroAmperAllowedChannel(ChannelAddress channelAddress) {  // DCM220, DCM224, DCP405 and MIO168
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isMicroAmperAllowed(subchannelIndex);
}

bool isAmperAllowedChannel(ChannelAddress channelAddress) {  // DCM220, DCM224, DCP405 and MIO168
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isAmperAllowed(subchannelIndex);
}

bool isRouteOpen(ChannelAddress channelAddress, bool &isRouteOpen, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isRouteOpen(subchannelIndex, isRouteOpen, err);
}

////////////////////////////////////////////////////////////////////////////////
// Function generator resource info.
////////////////////////////////////////////////////////////////////////////////

void getFunctionGeneratorAmplitudeInfo(ChannelAddress channelAddress, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->getFunctionGeneratorAmplitudeInfo(subchannelIndex, resourceIndex, resourceType, min, max, stepValues);
}

void getFunctionGeneratorFrequencyInfo(ChannelAddress channelAddress, int resourceIndex, float &min, float &max, StepValues *stepValues) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->getFunctionGeneratorFrequencyInfo(subchannelIndex, resourceIndex, min, max, stepValues);
}

const char *getFunctionGeneratorResourceLabel(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getFunctionGeneratorResourceLabel(subchannelIndex, resourceIndex);
}

FunctionGeneratorResourceType getFunctionGeneratorResourceType(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getFunctionGeneratorResourceType(subchannelIndex, resourceIndex);
}

////////////////////////////////////////////////////////////////////////////////
// Calibration (per subchannel).
////////////////////////////////////////////////////////////////////////////////

bool loadChannelCalibration(ChannelAddress channelAddress, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->loadChannelCalibration(subchannelIndex, err);
}

bool saveChannelCalibration(ChannelAddress channelAddress, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->saveChannelCalibration(subchannelIndex, err);
}

void enableVoltageCalibration(ChannelAddress channelAddress, bool enable) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->enableVoltageCalibration(subchannelIndex, enable);
}

void enableCurrentCalibration(ChannelAddress channelAddress, bool enable) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->enableCurrentCalibration(subchannelIndex, enable);
}

bool isVoltageCalibrationEnabled(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isVoltageCalibrationEnabled(subchannelIndex);
}

bool isCurrentCalibrationEnabled(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isCurrentCalibrationEnabled(subchannelIndex);
}

void getDefaultCalibrationPoints(ChannelAddress channelAddress, CalibrationValueType type, unsigned int &numPoints, float *&points) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->getDefaultCalibrationPoints(subchannelIndex, type, numPoints, points);
}

bool calibrationReadAdcValue(ChannelAddress channelAddress, float &adcValue, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->calibrationReadAdcValue(subchannelIndex, adcValue, err);
}

bool calibrationMeasure(ChannelAddress channelAddress, float &measuredValue, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->calibrationMeasure(subchannelIndex, measuredValue, err);
}

CalibrationValueType getCalibrationValueType(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCalibrationValueType(subchannelIndex);
}

bool isCalibrationValueSource(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isCalibrationValueSource(subchannelIndex);
}

void initChannelCalibration(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->initChannelCalibration(subchannelIndex);
}

void startChannelCalibration(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->startChannelCalibration(subchannelIndex);
}

void stopChannelCalibration(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    g_slots[slotIndex]->stopChannelCalibration(subchannelIndex);
}

unsigned int getMaxCalibrationPoints(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getMaxCalibrationPoints(subchannelIndex);
}

bool isConstantVoltageMode(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isConstantVoltageMode(subchannelIndex);
}

const char *getCalibrationValueRangeDescription(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getCalibrationValueRangeDescription(subchannelIndex);
}

////////////////////////////////////////////////////////////////////////////////
// Dlog resources (per subchannel) and dlog start/stop (per slot).
////////////////////////////////////////////////////////////////////////////////

int getNumDlogResources(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getNumDlogResources(subchannelIndex);
}

DlogResourceType getDlogResourceType(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceType(subchannelIndex, resourceIndex);
}

dlog_file::DataType getDlogResourceDataType(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceDataType(subchannelIndex, resourceIndex);
}

double getDlogResourceTransformOffset(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceTransformOffset(subchannelIndex, resourceIndex);
}

double getDlogResourceTransformScale(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceTransformScale(subchannelIndex, resourceIndex);
}

const char *getDlogResourceLabel(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceLabel(subchannelIndex, resourceIndex);
}

float getDlogResourceMinPeriod(ChannelAddress channelAddress, int resourceIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceMinPeriod(subchannelIndex, resourceIndex);
}

bool isDlogPeriodAllowed(ChannelAddress channelAddress, int resourceIndex, float period) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isDlogPeriodAllowed(subchannelIndex, resourceIndex, period);
}

void onStartDlog(int slotIndex) {
    g_slots[slotIndex]->onStartDlog();
}

void onStopDlog(int slotIndex) {
    g_slots[slotIndex]->onStopDlog();
}

////////////////////////////////////////////////////////////////////////////////
// Subchannel addressing/labels (per subchannel).
////////////////////////////////////////////////////////////////////////////////

size_t getChannelLabelMaxLength(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getChannelLabelMaxLength(subchannelIndex);
}

bool isValidSubchannelIndex(ChannelAddress channelAddress) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->isValidSubchannelIndex(subchannelIndex);
}

eez_err_t getChannelLabel(ChannelAddress channelAddress, const char *&label) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getChannelLabel(subchannelIndex, label);
}

eez_err_t getChannelColor(ChannelAddress channelAddress, uint8_t &color) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getChannelColor(subchannelIndex, color);
}

bool getRelayCycles(ChannelAddress channelAddress, uint32_t &relayCycles, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getRelayCycles(subchannelIndex, relayCycles, err);
}

size_t getChannelPinLabelMaxLength(ChannelAddress channelAddress, int pin) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getChannelPinLabelMaxLength(subchannelIndex, pin);
}

const char *getDefaultChannelPinLabel(ChannelAddress channelAddress, int pin) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getDefaultChannelPinLabel(subchannelIndex, pin);
}

eez_err_t getChannelPinLabel(ChannelAddress channelAddress, int pin, const char *&label) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->getChannelPinLabel(subchannelIndex, pin, label);
}

eez_err_t setChannelPinLabel(ChannelAddress channelAddress, int pin, const char *label, int length) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->setChannelPinLabel(subchannelIndex, pin, label, length);
}

////////////////////////////////////////////////////////////////////////////////
// Switch matrix (implemented only by SMX46; row/column index, not subchannel-addressed).
////////////////////////////////////////////////////////////////////////////////

bool getSwitchMatrixNumRows(int slotIndex, int &numRows, int *err) {
    return g_slots[slotIndex]->getSwitchMatrixNumRows(numRows, err);
}

bool setSwitchMatrixRowLabel(int slotIndex, int rowIndex, const char *label, int *err) {
    return g_slots[slotIndex]->setSwitchMatrixRowLabel(rowIndex, label, err);
}

bool getSwitchMatrixRowLabel(int slotIndex, int rowIndex, char *label, size_t labelLength, int *err) {
    return g_slots[slotIndex]->getSwitchMatrixRowLabel(rowIndex, label, labelLength, err);
}

bool getSwitchMatrixNumColumns(int slotIndex, int &numColumns, int *err) {
    return g_slots[slotIndex]->getSwitchMatrixNumColumns(numColumns, err);
}

bool setSwitchMatrixColumnLabel(int slotIndex, int columnIndex, const char *label, int *err) {
    return g_slots[slotIndex]->setSwitchMatrixColumnLabel(columnIndex, label, err);
}

bool getSwitchMatrixColumnLabel(int slotIndex, int columnIndex, char *label, size_t labelLength, int *err) {
    return g_slots[slotIndex]->getSwitchMatrixColumnLabel(columnIndex, label, labelLength, err);
}

////////////////////////////////////////////////////////////////////////////////
// Slot-level (module) operations - no subchannel involved.
////////////////////////////////////////////////////////////////////////////////

uint16_t getModuleType(int slotIndex) {
    return g_slots[slotIndex]->moduleType;
}

const char *getModuleName(int slotIndex) {
    return g_slots[slotIndex]->moduleName;
}

const char *getModuleBrand(int slotIndex) {
    return g_slots[slotIndex]->moduleBrand;
}

FlashMethod getFlashMethod(int slotIndex) {
    return g_slots[slotIndex]->flashMethod;
}

bool isSpiCrcCalculationEnabled(int slotIndex) {
    return g_slots[slotIndex]->spiCrcCalculationEnable;
}

uint32_t getSpiBaudRatePrescaler(int slotIndex) {
    return g_slots[slotIndex]->spiBaudRatePrescaler;
}

uint8_t getNumPowerChannels(int slotIndex) {
    return g_slots[slotIndex]->numPowerChannels;
}

uint8_t getNumOtherChannels(int slotIndex) {
    return g_slots[slotIndex]->numOtherChannels;
}

bool isFirmwareInstalled(int slotIndex) {
    return g_slots[slotIndex]->firmwareInstalled;
}

void setFirmwareInstalled(int slotIndex, bool value) {
    g_slots[slotIndex]->firmwareInstalled = value;
}

uint16_t getModuleRevision(int slotIndex) {
    return g_slots[slotIndex]->moduleRevision;
}

void setModuleRevision(int slotIndex, uint16_t moduleRevision) {
    g_slots[slotIndex]->moduleRevision = moduleRevision;
}

bool isModuleEnabled(int slotIndex) {
    return g_slots[slotIndex]->enabled;
}

void setModuleEnabledField(int slotIndex, bool enabled) {
    g_slots[slotIndex]->enabled = enabled;
}

void setEnabled(int slotIndex, bool value) {
    g_slots[slotIndex]->setEnabled(value);
}

void setSlotIndexField(int slotIndex) {
    g_slots[slotIndex]->slotIndex = slotIndex;
}

void boot(int slotIndex) {
    g_slots[slotIndex]->boot();
}

void tick(int slotIndex) {
    g_slots[slotIndex]->tick();
}

void writeUnsavedData(int slotIndex) {
    g_slots[slotIndex]->writeUnsavedData();
}

void onPowerDown(int slotIndex) {
    g_slots[slotIndex]->onPowerDown();
}

void resync(int slotIndex) {
    g_slots[slotIndex]->resync();
}

void onSpiIrq(int slotIndex) {
    g_slots[slotIndex]->onSpiIrq();
}

void onSpiDmaTransferCompleted(int slotIndex, int status) {
    g_slots[slotIndex]->onSpiDmaTransferCompleted(status);
}

void initChannels(int slotIndex) {
    g_slots[slotIndex]->initChannels();
}

void resetConfiguration(int slotIndex) {
    g_slots[slotIndex]->resetConfiguration();
}

void onLowPriorityThreadMessage(int slotIndex, uint8_t type, uint32_t param) {
    g_slots[slotIndex]->onLowPriorityThreadMessage(type, param);
}

void onHighPriorityThreadMessage(int slotIndex, uint8_t type, uint32_t param) {
    g_slots[slotIndex]->onHighPriorityThreadMessage(type, param);
}

eez::gui::Page *getPageFromId(int slotIndex, int pageId) {
    return g_slots[slotIndex]->getPageFromId(pageId);
}

void animatePageAppearance(int slotIndex, int previousPageId, int activePageId) {
    g_slots[slotIndex]->animatePageAppearance(previousPageId, activePageId);
}

int getSlotView(int slotIndex, SlotViewType slotViewType, int cursor) {
    return g_slots[slotIndex]->getSlotView(slotViewType, slotIndex, cursor);
}

int getSlotSettingsPageId(int slotIndex) {
    return g_slots[slotIndex]->getSlotSettingsPageId();
}

int getLabelsAndColorsPageId(int slotIndex) {
    return g_slots[slotIndex]->getLabelsAndColorsPageId();
}

TestResult getTestResult(int slotIndex) {
    return g_slots[slotIndex]->getTestResult();
}

void setTestResult(int slotIndex, TestResult testResult) {
    g_slots[slotIndex]->setTestResult(testResult);
}

void setIdw(int slotIndex, uint32_t idw0, uint32_t idw1, uint32_t idw2) {
    g_slots[slotIndex]->idw0 = idw0;
    g_slots[slotIndex]->idw1 = idw1;
    g_slots[slotIndex]->idw2 = idw2;
}

uint32_t getIdw0(int slotIndex) {
    return g_slots[slotIndex]->idw0;
}

uint32_t getIdw1(int slotIndex) {
    return g_slots[slotIndex]->idw1;
}

uint32_t getIdw2(int slotIndex) {
    return g_slots[slotIndex]->idw2;
}

uint8_t getFirmwareMajorVersion(int slotIndex) {
    return g_slots[slotIndex]->firmwareMajorVersion;
}

uint8_t getFirmwareMinorVersion(int slotIndex) {
    return g_slots[slotIndex]->firmwareMinorVersion;
}

bool isFirmwareVersionAcquired(int slotIndex) {
    return g_slots[slotIndex]->firmwareVersionAcquired;
}

void setFirmwareVersionAcquired(int slotIndex, bool value) {
    g_slots[slotIndex]->firmwareVersionAcquired = value;
}

bool isFirmwareBasedModule(int slotIndex) {
    return g_slots[slotIndex]->firmareBasedModule;
}

void setFirmwareMajorVersion(int slotIndex, uint8_t value) {
    g_slots[slotIndex]->firmwareMajorVersion = value;
}

void setFirmwareMinorVersion(int slotIndex, uint8_t value) {
    g_slots[slotIndex]->firmwareMinorVersion = value;
}

void resetProfileToDefaults(int slotIndex, uint8_t *buffer) {
    g_slots[slotIndex]->resetProfileToDefaults(buffer);
}

void getProfileParameters(int slotIndex, uint8_t *buffer) {
    g_slots[slotIndex]->getProfileParameters(buffer);
}

void setProfileParameters(int slotIndex, uint8_t *buffer, bool mismatch, int recallOptions) {
    g_slots[slotIndex]->setProfileParameters(buffer, mismatch, recallOptions);
}

bool getProfileOutputEnable(int slotIndex, uint8_t *buffer) {
    return g_slots[slotIndex]->getProfileOutputEnable(buffer);
}

float getProfileUSet(int slotIndex, uint8_t *buffer) {
    return g_slots[slotIndex]->getProfileUSet(buffer);
}

float getProfileISet(int slotIndex, uint8_t *buffer) {
    return g_slots[slotIndex]->getProfileISet(buffer);
}

void resetPowerChannelProfileToDefaults(ChannelAddress channelAddress, int powerChannelIndex, uint8_t *buffer) {
    g_slots[channelAddress.slotIndex]->resetPowerChannelProfileToDefaults(powerChannelIndex, buffer);
}

void getPowerChannelProfileParameters(ChannelAddress channelAddress, int powerChannelIndex, uint8_t *buffer) {
    g_slots[channelAddress.slotIndex]->getPowerChannelProfileParameters(powerChannelIndex, buffer);
}

void setPowerChannelProfileParameters(ChannelAddress channelAddress, int powerChannelIndex, uint8_t *buffer, bool mismatch, int recallOptions, int &numTrackingChannels) {
    g_slots[channelAddress.slotIndex]->setPowerChannelProfileParameters(powerChannelIndex, buffer, mismatch, recallOptions, numTrackingChannels);
}

bool testAutoRecallValuesMatch(ChannelAddress channelAddress, uint8_t *bufferRecall, uint8_t *bufferDefault) {
    return g_slots[channelAddress.slotIndex]->testAutoRecallValuesMatch(bufferRecall, bufferDefault);
}

float getMaxTemperature(int slotIndex) {
    return g_slots[slotIndex]->getMaxTemperature();
}

bool measureTemperature(ChannelAddress channelAddress, float &temperature, int *err) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
    return g_slots[slotIndex]->measureTemperature(subchannelIndex, temperature, err);
}

int diskDriveInitialize(int slotIndex) {
    return g_slots[slotIndex]->diskDriveInitialize();
}

int diskDriveStatus(int slotIndex) {
    return g_slots[slotIndex]->diskDriveStatus();
}

int diskDriveRead(int slotIndex, uint8_t *buff, uint32_t sector) {
    return g_slots[slotIndex]->diskDriveRead(buff, sector);
}

int diskDriveWrite(int slotIndex, uint8_t *buff, uint32_t sector) {
    return g_slots[slotIndex]->diskDriveWrite(buff, sector);
}

int diskDriveIoctl(int slotIndex, uint8_t cmd, void *buff) {
    return g_slots[slotIndex]->diskDriveIoctl(cmd, buff);
}

const char *getLabelOrDefault(int slotIndex) {
    return g_slots[slotIndex]->getLabelOrDefault();
}

const char *getDefaultLabel(int slotIndex) {
    return g_slots[slotIndex]->getDefaultLabel();
}

const char *getLabel(int slotIndex) {
    return g_slots[slotIndex]->getLabel();
}

eez_err_t getLabel(int slotIndex, const char *&label) {
    return g_slots[slotIndex]->getLabel(label);
}

uint8_t getColor(int slotIndex) {
    return g_slots[slotIndex]->getColor();
}

eez_err_t getColor(int slotIndex, uint8_t &color) {
    return g_slots[slotIndex]->getColor(color);
}

eez_err_t setLabel(int slotIndex, const char *label, int length) {
    return g_slots[slotIndex]->setLabel(label, length);
}

eez_err_t setColor(int slotIndex, uint8_t color) {
    return g_slots[slotIndex]->setColor(color);
}

int getNumSubchannels(int slotIndex) {
    return g_slots[slotIndex]->getNumSubchannels();
}

int getSubchannelIndexFromRelativeChannelIndex(int slotIndex, int relativeChannelIndex) {
    return g_slots[slotIndex]->getSubchannelIndexFromRelativeChannelIndex(relativeChannelIndex);
}

const char *getPinoutFile(int slotIndex) {
    return g_slots[slotIndex]->getPinoutFile();
}

void copyTo(int slotIndex, int destSlotIndex) {
    g_slots[slotIndex]->copyTo(destSlotIndex);
}

bool isCopyToAvailable(int slotIndex) {
    return g_slots[slotIndex]->isCopyToAvailable();
}

bool isResyncSupported(int slotIndex) {
    return g_slots[slotIndex]->isResyncSupported;
}

bool writePowerChannelProfileProperties(int slotIndex, psu::profile::WriteContext &ctx, const uint8_t *buffer) {
    return g_slots[slotIndex]->writePowerChannelProfileProperties(ctx, buffer);
}

bool readPowerChannelProfileProperties(int slotIndex, psu::profile::ReadContext &ctx, uint8_t *buffer) {
    return g_slots[slotIndex]->readPowerChannelProfileProperties(ctx, buffer);
}

bool writeProfileProperties(int slotIndex, psu::profile::WriteContext &ctx, const uint8_t *buffer) {
    return g_slots[slotIndex]->writeProfileProperties(ctx, buffer);
}

bool readProfileProperties(int slotIndex, psu::profile::ReadContext &ctx, uint8_t *buffer) {
    return g_slots[slotIndex]->readProfileProperties(ctx, buffer);
}

} // namespace channel_dispatcher
} // namespace psu
} // namespace eez
