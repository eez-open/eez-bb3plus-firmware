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
            if (channel.isOk() && channel.slotAndSubchannelIndex.subchannelIndex == 0) {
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
        if (CH_NUM < 2 || PowerChannel::get(0).slotAndSubchannelIndex.slotIndex != 0 || PowerChannel::get(1).slotAndSubchannelIndex.slotIndex != 1) {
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

            channel.setVoltage(getUMin(channel.slotAndSubchannelIndex));
            channel.setVoltageLimit(MIN(PowerChannel::get(0).getVoltageLimit(), PowerChannel::get(1).getVoltageLimit()));

            channel.setCurrent(getIMin(channel.slotAndSubchannelIndex));
            channel.setCurrentLimit(MIN(PowerChannel::get(0).getCurrentLimit(), PowerChannel::get(1).getCurrentLimit()));

            channel.u.triggerLevel = getUMin(channel.slotAndSubchannelIndex);
            channel.i.triggerLevel = getIMin(channel.slotAndSubchannelIndex);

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

        if (persist_conf::isMaxView() && persist_conf::getMaxSlotIndex() == PowerChannel::get(1).slotAndSubchannelIndex.slotIndex) {
            persist_conf::setMaxSlotIndex(PowerChannel::get(0).slotAndSubchannelIndex.slotIndex);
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
                    uMin = MAX(uMin, getUMin(trackingChannel.slotAndSubchannelIndex));
                    iMin = MAX(iMin, getIMin(trackingChannel.slotAndSubchannelIndex));
                    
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

                    trackingChannel.setVoltage(MAX(uMin, getUMin(trackingChannel.slotAndSubchannelIndex)));
                    trackingChannel.setVoltageLimit(MAX(voltageLimit, getUMin(trackingChannel.slotAndSubchannelIndex)));

                    trackingChannel.setCurrent(MAX(iMin, getIMin(trackingChannel.slotAndSubchannelIndex)));
                    trackingChannel.setCurrentLimit(MAX(currentLimit, getIMin(trackingChannel.slotAndSubchannelIndex)));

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

float getPowerMinLimit(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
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
        bool triggerModeEnabled = getVoltageTriggerMode(channel.slotAndSubchannelIndex) != TRIGGER_MODE_FIXED || getCurrentTriggerMode(channel.slotAndSubchannelIndex) != TRIGGER_MODE_FIXED;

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

            if (isTripped(channel.slotAndSubchannelIndex, powerChannelIndex)) {
                if (err) {
                    *err = SCPI_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION;
                }
                return false;
            }

            if (!persist_conf::devConf.outputProtectionMeasureDisabled && isErrorInputVoltageDetectedWhenChannellIsOff(channel.slotAndSubchannelIndex, powerChannelIndex)) {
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
            outputEnableOnNextSync(channel.slotAndSubchannelIndex, enable);
        }
        syncOutputEnable();
    }

    return true;
}

void disableOutputForAllChannels() {
    for (int i = 0; i < CH_NUM; i++) {
        PowerChannel &channel = PowerChannel::get(i);
        if (channel.isOutputEnabled()) {
            outputEnableOnNextSync(channel.slotAndSubchannelIndex, false);
        }
    }

    syncOutputEnable();
}

void disableOutputForAllTrackingChannels() {
    for (int i = 0; i < CH_NUM; i++) {
        PowerChannel &channel = PowerChannel::get(i);
        if (channel.flags.trackingEnabled && channel.isOutputEnabled()) {
            outputEnableOnNextSync(channel.slotAndSubchannelIndex, false);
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

float *getDwellList(SlotAndSubchannelIndex slotAndSubchannelIndex, uint16_t *listLength) {
    return list::getDwellList(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex), listLength);
}

float *getVoltageList(SlotAndSubchannelIndex slotAndSubchannelIndex, uint16_t *listLength) {
    return list::getVoltageList(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex), listLength);
}

float *getCurrentList(SlotAndSubchannelIndex slotAndSubchannelIndex, uint16_t *listLength) {
    return list::getCurrentList(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex), listLength);
}

uint16_t getListCount(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    return list::getListCount(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex));
}

bool isListEmpty(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    return list::isListEmpty(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex));
}

bool areListLengthsEquivalent(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    return list::areListLengthsEquivalent(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex));
}

bool areVoltageAndDwellListLengthsEquivalent(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    return list::areVoltageAndDwellListLengthsEquivalent(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex));
}

bool areCurrentAndDwellListLengthsEquivalent(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    return list::areCurrentAndDwellListLengthsEquivalent(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex));
}

bool areVoltageAndCurrentListLengthsEquivalent(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    return list::areVoltageAndCurrentListLengthsEquivalent(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex));
}

void resetChannelList(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    list::resetChannelList(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex));
}

void executionStartList(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    list::executionStart(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex));
}

int maxListsSize(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    return list::maxListsSize(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex));
}

bool setListValue(SlotAndSubchannelIndex slotAndSubchannelIndex, int16_t it, int *err) {
    return list::setListValue(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex), it, err);
}

bool isListActive(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    return list::isActive(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex));
}

bool getCurrentDwellTime(SlotAndSubchannelIndex slotAndSubchannelIndex, int32_t &remaining, uint32_t &total) {
    return list::getCurrentDwellTime(*PowerChannel::getBySlotIndex(slotAndSubchannelIndex), remaining, total);
}

const char *copyChannelToChannel(int srcChannelIndex, int dstChannelIndex) {
    PowerChannel &srcChannel = PowerChannel::get(srcChannelIndex);
    PowerChannel &dstChannel = PowerChannel::get(dstChannelIndex);

    float voltageLimit;
    if (srcChannel.u.limit < channel_dispatcher::getUMaxLimit(dstChannel.slotAndSubchannelIndex)) {
        voltageLimit = srcChannel.u.limit;
    } else {
        voltageLimit = channel_dispatcher::getUMaxLimit(dstChannel.slotAndSubchannelIndex);
    }

    float currentLimit;
    if (srcChannel.i.limit < channel_dispatcher::getIMaxLimit(dstChannel.slotAndSubchannelIndex)) {
        currentLimit = srcChannel.i.limit;
    } else {
        currentLimit = channel_dispatcher::getIMaxLimit(dstChannel.slotAndSubchannelIndex);
    }

    float powerLimit;
    if (srcChannel.p_limit < channel_dispatcher::getPowerMaxLimit(dstChannel.slotAndSubchannelIndex)) {
        powerLimit = srcChannel.p_limit;
    } else {
        powerLimit = channel_dispatcher::getPowerMaxLimit(dstChannel.slotAndSubchannelIndex);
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
        if (voltageList[i] > channel_dispatcher::getUMaxLimit(dstChannel.slotAndSubchannelIndex)) {
            return "Voltage list value overflow.";
        }
    }

    uint16_t currentListLength;
    float *currentList = list::getCurrentList(srcChannel, &currentListLength);

    for (int i = 0; i < currentListLength; i++) {
        if (currentList[i] > channel_dispatcher::getIMaxLimit(dstChannel.slotAndSubchannelIndex)) {
            return "Current list value overflow.";
        }
    }

    if (!isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_COPY_CHANNEL_TO_CHANNEL, (srcChannelIndex << 8) | dstChannelIndex);
        return nullptr;
    }

    channel_dispatcher::outputEnable(dstChannel.slotAndSubchannelIndex, false, nullptr);

    channel_dispatcher::setVoltage(dstChannel.slotAndSubchannelIndex, srcChannel.getUSet());
    channel_dispatcher::setVoltageStep(dstChannel.slotAndSubchannelIndex, srcChannel.u.step);
    channel_dispatcher::setVoltageLimit(dstChannel.slotAndSubchannelIndex, voltageLimit);

    channel_dispatcher::setCurrent(dstChannel.slotAndSubchannelIndex, srcChannel.getISet());
    channel_dispatcher::setCurrentStep(dstChannel.slotAndSubchannelIndex, srcChannel.i.step);
    channel_dispatcher::setCurrentLimit(dstChannel.slotAndSubchannelIndex, currentLimit);

    channel_dispatcher::setPowerLimit(dstChannel.slotAndSubchannelIndex, powerLimit);

    channel_dispatcher::setOvpParameters(dstChannel.slotAndSubchannelIndex, srcChannel.prot_conf.flags.u_state, srcChannel.prot_conf.flags.u_type, srcChannel.prot_conf.u_level, srcChannel.prot_conf.u_delay);
    channel_dispatcher::setOcpParameters(dstChannel.slotAndSubchannelIndex, srcChannel.prot_conf.flags.i_state, srcChannel.prot_conf.i_delay);
    channel_dispatcher::setOppParameters(dstChannel.slotAndSubchannelIndex, srcChannel.prot_conf.flags.p_state, srcChannel.prot_conf.p_level, srcChannel.prot_conf.p_delay);

#ifdef EEZ_PLATFORM_SIMULATOR
    channel_dispatcher::setLoadEnabled(dstChannel.slotAndSubchannelIndex, srcChannel.simulator.load_enabled);
    channel_dispatcher::setLoad(dstChannel.slotAndSubchannelIndex, srcChannel.simulator.load);
#endif

    channel_dispatcher::remoteSensingEnable(dstChannel.slotAndSubchannelIndex, srcChannel.flags.senseEnabled);

    if (dstChannel.params.features & CH_FEATURE_RPROG) {
        dstChannel.flags.rprogEnabled = srcChannel.flags.rprogEnabled;
    }

    channel_dispatcher::setDisplayViewSettings(dstChannel.slotAndSubchannelIndex, srcChannel.displayValues, srcChannel.ytViewRate);

    channel_dispatcher::setVoltageTriggerMode(dstChannel.slotAndSubchannelIndex, (TriggerMode)srcChannel.flags.voltageTriggerMode);
    channel_dispatcher::setCurrentTriggerMode(dstChannel.slotAndSubchannelIndex, (TriggerMode)srcChannel.flags.currentTriggerMode);
    channel_dispatcher::setTriggerOutputState(dstChannel.slotAndSubchannelIndex, srcChannel.flags.triggerOutputState);
    channel_dispatcher::setTriggerOnListStop(dstChannel.slotAndSubchannelIndex, (TriggerOnListStop)srcChannel.flags.triggerOnListStop);

    channel_dispatcher::setTriggerVoltage(dstChannel.slotAndSubchannelIndex, srcChannel.u.triggerLevel);
    channel_dispatcher::setTriggerCurrent(dstChannel.slotAndSubchannelIndex, srcChannel.i.triggerLevel);

    channel_dispatcher::setVoltageRampDuration(dstChannel.slotAndSubchannelIndex, srcChannel.u.rampDuration);
    channel_dispatcher::setCurrentRampDuration(dstChannel.slotAndSubchannelIndex, srcChannel.i.rampDuration);

    channel_dispatcher::setOutputDelayDuration(dstChannel.slotAndSubchannelIndex, srcChannel.outputDelayDuration);

    channel_dispatcher::setListCount(dstChannel.slotAndSubchannelIndex, list::getListCount(srcChannel));

    channel_dispatcher::setCurrentRangeSelectionMode(dstChannel.slotAndSubchannelIndex, (CurrentRangeSelectionMode)srcChannel.flags.currentRangeSelectionMode);
    channel_dispatcher::enableAutoSelectCurrentRange(dstChannel.slotAndSubchannelIndex, srcChannel.flags.autoSelectCurrentRange);

    channel_dispatcher::setDwellList(dstChannel.slotAndSubchannelIndex, dwellList, dwellListLength);
    channel_dispatcher::setVoltageList(dstChannel.slotAndSubchannelIndex, voltageList, voltageListLength);
    channel_dispatcher::setCurrentList(dstChannel.slotAndSubchannelIndex, currentList, currentListLength);

    if (srcChannel.flags.voltageTriggerMode == TRIGGER_MODE_FUNCTION_GENERATOR) {
        function_generator::copyTo(srcChannel.slotAndSubchannelIndex.slotIndex, srcChannel.slotAndSubchannelIndex.subchannelIndex, dstChannel.slotAndSubchannelIndex.slotIndex, dstChannel.slotAndSubchannelIndex.subchannelIndex, 0);
    }

    if (srcChannel.flags.currentTriggerMode == TRIGGER_MODE_FUNCTION_GENERATOR) {
        function_generator::copyTo(srcChannel.slotAndSubchannelIndex.slotIndex, srcChannel.slotAndSubchannelIndex.subchannelIndex, dstChannel.slotAndSubchannelIndex.slotIndex, dstChannel.slotAndSubchannelIndex.subchannelIndex, 1);
    }

    return nullptr;
}

////////////////////////////////////////////////////////////////////////////////
// Direct read/write accessors for power channel state, see comment in header.
////////////////////////////////////////////////////////////////////////////////
bool isPowerChannel(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    return PowerChannel::getBySlotIndex(slotAndSubchannelIndex) != nullptr;
}

bool getSlotAndSubchannelIndexFromPowerChannelIndex(int powerChannelIndex, int &slotIndex, int &subchannelIndex) {
    if (powerChannelIndex < 0 || powerChannelIndex >= CH_NUM) {
        return false;
    }
    PowerChannel &channel = PowerChannel::get(powerChannelIndex);
    slotIndex = channel.slotAndSubchannelIndex.slotIndex;
    subchannelIndex = channel.slotAndSubchannelIndex.subchannelIndex;
    return true;
}


////////////////////////////////////////////////////////////////////////////////
// Implemented in the power modules (DCM220, DCM224, DCP405) but not in any other module.
////////////////////////////////////////////////////////////////////////////////

bool isTrackingAllowed(SlotAndSubchannelIndex slotAndSubchannelIndex, CouplingType couplingType, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isTrackingAllowed(subchannelIndex, couplingType, err);
}

float getValuePrecision(SlotAndSubchannelIndex slotAndSubchannelIndex, Unit unit, float value) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getValuePrecision(subchannelIndex, unit, value);
}

float roundChannelValue(SlotAndSubchannelIndex slotAndSubchannelIndex, Unit unit, float value) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->roundChannelValue(subchannelIndex, unit, value);
}

float getUSet(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getUSet(subchannelIndex);
}

float getUMon(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getUMon(subchannelIndex);
}

float getUMonLast(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getUMonLast(subchannelIndex);
}

float getUMonDac(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getUMonDac(subchannelIndex);
}

float getUMonDacLast(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getUMonDacLast(subchannelIndex);
}

float getUMonAdc(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getUMonAdc(subchannelIndex);
}

float getIMonAdc(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getIMonAdc(subchannelIndex);
}

float getULimit(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getULimit(subchannelIndex);
}

float getUMaxLimit(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getUMaxLimit(subchannelIndex);
}

float getUMin(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getUMin(subchannelIndex);
}

float getUDef(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getUDef(subchannelIndex);
}

float getUMax(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getUMax(subchannelIndex);
}

float getUMaxOvpLimit(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getUMaxOvpLimit(subchannelIndex);
}

float getUMaxOvpLevel(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getUMaxOvpLevel(subchannelIndex);
}

float getUProtectionLevel(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getUProtectionLevel(subchannelIndex);
}

static float g_setVoltageValues[CH_MAX];
void setVoltageInPsuThread(int powerChannelIndex) {
    PowerChannel &channel = PowerChannel::get(powerChannelIndex);
    g_slots[channel.slotAndSubchannelIndex.slotIndex]->setVoltageEx(channel.slotAndSubchannelIndex.subchannelIndex, g_setVoltageValues[powerChannelIndex]);
}

void setVoltage(SlotAndSubchannelIndex slotAndSubchannelIndex, float voltage) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel && !isPsuThread()) {
        g_setVoltageValues[channel->powerChannelIndex] = voltage;
        sendMessageToPsu(PSU_MESSAGE_SET_VOLTAGE, channel->powerChannelIndex);
        return;
    }
    g_slots[slotIndex]->setVoltageEx(subchannelIndex, voltage);
}

void setVoltageStep(SlotAndSubchannelIndex slotAndSubchannelIndex, float voltageStep) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setVoltageStep(subchannelIndex, voltageStep);
}

static float g_setVoltageLimitValues[CH_MAX];
void setVoltageLimitInPsuThread(int powerChannelIndex) {
    PowerChannel &channel = PowerChannel::get(powerChannelIndex);
    g_slots[channel.slotAndSubchannelIndex.slotIndex]->setVoltageLimit(channel.slotAndSubchannelIndex.subchannelIndex, g_setVoltageLimitValues[powerChannelIndex]);
}

void setVoltageLimit(SlotAndSubchannelIndex slotAndSubchannelIndex, float limit) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel && !isPsuThread()) {
        g_setVoltageLimitValues[channel->powerChannelIndex] = limit;
        sendMessageToPsu(PSU_MESSAGE_SET_VOLTAGE_LIMIT, channel->powerChannelIndex);
        return;
    }
    g_slots[slotIndex]->setVoltageLimit(subchannelIndex, limit);
}

void setOvpParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int state, int type, float level, float delay) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setOvpParameters(subchannelIndex, state, type, level, delay);
}

void setOvpState(SlotAndSubchannelIndex slotAndSubchannelIndex, int state) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setOvpState(subchannelIndex, state);
}

void setOvpType(SlotAndSubchannelIndex slotAndSubchannelIndex, int type) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setOvpType(subchannelIndex, type);
}

void setOvpLevel(SlotAndSubchannelIndex slotAndSubchannelIndex, float level) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setOvpLevel(subchannelIndex, level);
}

void setOvpDelay(SlotAndSubchannelIndex slotAndSubchannelIndex, float delay) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setOvpDelay(subchannelIndex, delay);
}

float getISet(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getISet(subchannelIndex);
}

float getIMon(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getIMon(subchannelIndex);
}

float getIMonLast(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getIMonLast(subchannelIndex);
}

float getIMonDac(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getIMonDac(subchannelIndex);
}

float getILimit(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getILimit(subchannelIndex);
}

float getIMaxLimit(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getIMaxLimit(subchannelIndex);
}

float getIMin(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getIMin(subchannelIndex);
}

float getIDef(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getIDef(subchannelIndex);
}

float getIMax(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getIMax(subchannelIndex);
}

static float g_setCurrentValues[CH_MAX];
void setCurrentInPsuThread(int powerChannelIndex) {
    PowerChannel &channel = PowerChannel::get(powerChannelIndex);
    g_slots[channel.slotAndSubchannelIndex.slotIndex]->setCurrentEx(channel.slotAndSubchannelIndex.subchannelIndex, g_setCurrentValues[powerChannelIndex]);
}

void setCurrent(SlotAndSubchannelIndex slotAndSubchannelIndex, float current) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel && !isPsuThread()) {
        g_setCurrentValues[channel->powerChannelIndex] = current;
        sendMessageToPsu(PSU_MESSAGE_SET_CURRENT, channel->powerChannelIndex);
        return;
    }
    g_slots[slotIndex]->setCurrentEx(subchannelIndex, current);
}

void setCurrentStep(SlotAndSubchannelIndex slotAndSubchannelIndex, float currentStep) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setCurrentStep(subchannelIndex, currentStep);
}

static float g_setCurrentLimitValues[CH_MAX];
void setCurrentLimitInPsuThread(int powerChannelIndex) {
    PowerChannel &channel = PowerChannel::get(powerChannelIndex);
    g_slots[channel.slotAndSubchannelIndex.slotIndex]->setCurrentLimit(channel.slotAndSubchannelIndex.subchannelIndex, g_setCurrentLimitValues[powerChannelIndex]);
}

void setCurrentLimit(SlotAndSubchannelIndex slotAndSubchannelIndex, float limit) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel && !isPsuThread()) {
        g_setCurrentLimitValues[channel->powerChannelIndex] = limit;
        sendMessageToPsu(PSU_MESSAGE_SET_CURRENT_LIMIT, channel->powerChannelIndex);
        return;
    }
    g_slots[slotIndex]->setCurrentLimit(subchannelIndex, limit);
}

void setOcpParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int state, float delay) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setOcpParameters(subchannelIndex, state, delay);
}

void setOcpState(SlotAndSubchannelIndex slotAndSubchannelIndex, int state) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setOcpState(subchannelIndex, state);
}

void setOcpDelay(SlotAndSubchannelIndex slotAndSubchannelIndex, float delay) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setOcpDelay(subchannelIndex, delay);
}

float getPowerLimit(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getPowerLimit(subchannelIndex);
}

float getPowerMaxLimit(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getPowerMaxLimit(subchannelIndex);
}

float getPowerDefaultLimit(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getPowerDefaultLimit(subchannelIndex);
}

float getPowerProtectionLevel(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getPowerProtectionLevel(subchannelIndex);
}

void setPowerLimit(SlotAndSubchannelIndex slotAndSubchannelIndex, float limit) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setPowerLimit(subchannelIndex, limit);
}

float getOppLevel(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getOppLevel(subchannelIndex);
}

float getOppMinLevel(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getOppMinLevel(subchannelIndex);
}

float getOppMaxLevel(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getOppMaxLevel(subchannelIndex);
}

float getOppDefaultLevel(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getOppDefaultLevel(subchannelIndex);
}

void setOppParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int state, float level, float delay) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setOppParameters(subchannelIndex, state, level, delay);
}

void setOppState(SlotAndSubchannelIndex slotAndSubchannelIndex, int state) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setOppState(subchannelIndex, state);
}

void setOppLevel(SlotAndSubchannelIndex slotAndSubchannelIndex, float level) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setOppLevel(subchannelIndex, level);
}

void setOppDelay(SlotAndSubchannelIndex slotAndSubchannelIndex, float delay) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setOppDelay(subchannelIndex, delay);
}

void setVoltageRampDuration(SlotAndSubchannelIndex slotAndSubchannelIndex, float duration) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setVoltageRampDuration(subchannelIndex, duration);
}

void setCurrentRampDuration(SlotAndSubchannelIndex slotAndSubchannelIndex, float duration) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setCurrentRampDuration(subchannelIndex, duration);
}

void setOutputDelayDuration(SlotAndSubchannelIndex slotAndSubchannelIndex, float duration) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setOutputDelayDuration(subchannelIndex, duration);
}

void outputEnableOnNextSync(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->outputEnableOnNextSync(subchannelIndex, enable);
}

void calibrationEnable(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel && !isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_CALIBRATION_ENABLE, (channel->powerChannelIndex << 8) | (enable ? 1 : 0));
        return;
    }
    g_slots[slotIndex]->calibrationEnable(subchannelIndex, enable);
}

void remoteSensingEnable(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel && !isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_REMOTE_SENSING_EANBLE, (channel->powerChannelIndex << 8) | (enable ? 1 : 0));
        return;
    }
    g_slots[slotIndex]->remoteSensingEnable(subchannelIndex, enable);
}

void remoteProgrammingEnable(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->remoteProgrammingEnable(subchannelIndex, enable);
}

bool isTripped(SlotAndSubchannelIndex slotAndSubchannelIndex, int &powerChannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isTripped(subchannelIndex, powerChannelIndex);
}

bool isSignificantInputVoltageDetectedWhenChannellIsOff(SlotAndSubchannelIndex slotAndSubchannelIndex, int &powerChannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isSignificantInputVoltageDetectedWhenChannellIsOff(subchannelIndex, powerChannelIndex);
}

bool isErrorInputVoltageDetectedWhenChannellIsOff(SlotAndSubchannelIndex slotAndSubchannelIndex, int &powerChannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isErrorInputVoltageDetectedWhenChannellIsOff(subchannelIndex, powerChannelIndex);
}

void clearProtection(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->clearProtection(subchannelIndex);
}

void clearOvpProtection(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->clearOvpProtection(subchannelIndex);
}

void clearOcpProtection(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->clearOcpProtection(subchannelIndex);
}

void clearOppProtection(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->clearOppProtection(subchannelIndex);
}

void clearOtpProtection(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->clearOtpProtection(subchannelIndex);
}

void disableProtection(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->disableProtection(subchannelIndex);
}

bool isOvpTripped(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isOvpTripped(subchannelIndex);
}

bool isOcpTripped(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isOcpTripped(subchannelIndex);
}

bool isOppTripped(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isOppTripped(subchannelIndex);
}

bool isOtpTripped(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isOtpTripped(subchannelIndex);
}

void setOtpParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int state, float level, float delay) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setOtpParameters(subchannelIndex, state, level, delay);
}

void setDisplayViewSettings(SlotAndSubchannelIndex slotAndSubchannelIndex, DisplayValue *displayValues, float ytViewRate) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setDisplayViewSettings(subchannelIndex, displayValues, ytViewRate);
}

TriggerMode getVoltageTriggerMode(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getVoltageTriggerMode(subchannelIndex);
}

void setVoltageTriggerMode(SlotAndSubchannelIndex slotAndSubchannelIndex, TriggerMode mode) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setVoltageTriggerMode(subchannelIndex, mode);
}

TriggerMode getCurrentTriggerMode(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getCurrentTriggerMode(subchannelIndex);
}

void setCurrentTriggerMode(SlotAndSubchannelIndex slotAndSubchannelIndex, TriggerMode mode) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setCurrentTriggerMode(subchannelIndex, mode);
}

bool getTriggerOutputState(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getTriggerOutputState(subchannelIndex);
}

void setTriggerOutputState(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setTriggerOutputState(subchannelIndex, enable);
}

TriggerOnListStop getTriggerOnListStop(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return (TriggerOnListStop)g_slots[slotIndex]->getTriggerOnListStop(subchannelIndex);
}

void setTriggerOnListStop(SlotAndSubchannelIndex slotAndSubchannelIndex, TriggerOnListStop value) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setTriggerOnListStop(subchannelIndex, value);
}

float getTriggerVoltage(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getTriggerVoltage(subchannelIndex);
}

void setTriggerVoltage(SlotAndSubchannelIndex slotAndSubchannelIndex, float value) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setTriggerVoltage(subchannelIndex, value);
}

float getTriggerCurrent(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getTriggerCurrent(subchannelIndex);
}

void setTriggerCurrent(SlotAndSubchannelIndex slotAndSubchannelIndex, float value) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setTriggerCurrent(subchannelIndex, value);
}

void setDwellList(SlotAndSubchannelIndex slotAndSubchannelIndex, float *list, uint16_t listLength) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setDwellList(subchannelIndex, list, listLength);
}

void setVoltageList(SlotAndSubchannelIndex slotAndSubchannelIndex, float *list, uint16_t listLength) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setVoltageList(subchannelIndex, list, listLength);
}

void setCurrentList(SlotAndSubchannelIndex slotAndSubchannelIndex, float *list, uint16_t listLength) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setCurrentList(subchannelIndex, list, listLength);
}

void setListCount(SlotAndSubchannelIndex slotAndSubchannelIndex, uint16_t value) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setListCount(subchannelIndex, value);
}

void setCurrentRangeSelectionMode(SlotAndSubchannelIndex slotAndSubchannelIndex, CurrentRangeSelectionMode mode) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel && !isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_SET_CURRENT_RANGE_SELECTION_MODE, (channel->powerChannelIndex << 8) | mode);
        return;
    }
    g_slots[slotIndex]->setCurrentRangeSelectionMode(subchannelIndex, mode);
}

void enableAutoSelectCurrentRange(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->enableAutoSelectCurrentRange(subchannelIndex, enable);
}

bool getSourcePwmState(SlotAndSubchannelIndex slotAndSubchannelIndex, bool &enabled, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getSourcePwmState(subchannelIndex, enabled, err);
}

bool setSourcePwmState(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enabled, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
	return g_slots[slotIndex]->setSourcePwmState(subchannelIndex, enabled, err);
}

int getPowerChannelIndex(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getPowerChannelIndex(subchannelIndex);
}

const ChannelParams *getChannelParams(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return (const ChannelParams *)g_slots[slotIndex]->getChannelParams(subchannelIndex);
}

bool isRemoteProgrammingEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isRemoteProgrammingEnabled(subchannelIndex);
}

bool isRemoteSensingEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isRemoteSensingEnabled(subchannelIndex);
}

bool isCalibrationEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isCalibrationEnabled(subchannelIndex);
}

bool isCalibrationExists(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isCalibrationExists(subchannelIndex);
}

bool isTrackingEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isTrackingEnabled(subchannelIndex);
}

bool isTestFailed(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isTestFailed(subchannelIndex);
}

bool isChannelOk(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isChannelOk(subchannelIndex);
}

bool isChannelTripped(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isChannelTripped(subchannelIndex);
}

bool isPowerOk(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isPowerOk(subchannelIndex);
}

bool hasSupportForCurrentDualRange(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->hasSupportForCurrentDualRange(subchannelIndex);
}

bool isAutoSelectCurrentRangeEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isAutoSelectCurrentRangeEnabled(subchannelIndex);
}

CurrentRangeSelectionMode getCurrentRangeSelectionMode(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return (CurrentRangeSelectionMode)g_slots[slotIndex]->getCurrentRangeSelectionMode(subchannelIndex);
}

uint8_t getCurrentCurrentRange(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getCurrentCurrentRange(subchannelIndex);
}

float getDualRangeMax(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDualRangeMax(subchannelIndex);
}

void setCurrentRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t currentRange) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setCurrentRange(subchannelIndex, currentRange);
}

bool isVoltageWithinRange(SlotAndSubchannelIndex slotAndSubchannelIndex, float u) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isVoltageWithinRange(subchannelIndex, u);
}

bool isVoltageLimitExceeded(SlotAndSubchannelIndex slotAndSubchannelIndex, float u) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isVoltageLimitExceeded(subchannelIndex, u);
}

bool isCurrentWithinRange(SlotAndSubchannelIndex slotAndSubchannelIndex, float i) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isCurrentWithinRange(subchannelIndex, i);
}

bool isCurrentLimitExceeded(SlotAndSubchannelIndex slotAndSubchannelIndex, float i) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isCurrentLimitExceeded(subchannelIndex, i);
}

bool isPowerLimitExceeded(SlotAndSubchannelIndex slotAndSubchannelIndex, float u, float i, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isPowerLimitExceeded(subchannelIndex, u, i, err);
}

bool isMaxCurrentLimited(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isMaxCurrentLimited(subchannelIndex);
}

MaxCurrentLimitCause getMaxCurrentLimitCause(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return (MaxCurrentLimitCause)g_slots[slotIndex]->getMaxCurrentLimitCause(subchannelIndex);
}

const PowerChannel::Value *getUValue(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return (const PowerChannel::Value *)g_slots[slotIndex]->getUValue(subchannelIndex);
}

const PowerChannel::Value *getIValue(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return (const PowerChannel::Value *)g_slots[slotIndex]->getIValue(subchannelIndex);
}

float getCurrentLimit(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getCurrentLimit(subchannelIndex);
}

float getVoltageStep(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getVoltageStep(subchannelIndex);
}

float getCurrentStep(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getCurrentStep(subchannelIndex);
}

void setVoltageStepRaw(SlotAndSubchannelIndex slotAndSubchannelIndex, float step) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setVoltageStepRaw(subchannelIndex, step);
}

void setCurrentStepRaw(SlotAndSubchannelIndex slotAndSubchannelIndex, float step) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setCurrentStepRaw(subchannelIndex, step);
}

float getVoltageRampDuration(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getVoltageRampDuration(subchannelIndex);
}

float getCurrentRampDuration(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getCurrentRampDuration(subchannelIndex);
}

float getOutputDelayDuration(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getOutputDelayDuration(subchannelIndex);
}

ChannelMode getMode(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return (ChannelMode)g_slots[slotIndex]->getMode(subchannelIndex);
}

const char *getModeStr(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getModeStr(subchannelIndex);
}

int getAdvancedOptionsPageId(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getAdvancedOptionsPageId(subchannelIndex);
}

int getOvpState(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getOvpState(subchannelIndex);
}

int getOvpType(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getOvpType(subchannelIndex);
}

float getOvpDelay(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getOvpDelay(subchannelIndex);
}

int getOcpState(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getOcpState(subchannelIndex);
}

float getOcpDelay(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getOcpDelay(subchannelIndex);
}

int getOppState(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getOppState(subchannelIndex);
}

float getOppDelay(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getOppDelay(subchannelIndex);
}

void getDisplayValues(SlotAndSubchannelIndex slotAndSubchannelIndex, DisplayValue outDisplayValues[2]) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->getDisplayValues(subchannelIndex, outDisplayValues);
}

float getDisplayValueRange(SlotAndSubchannelIndex slotAndSubchannelIndex, int displayValueIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDisplayValueRange(subchannelIndex, displayValueIndex);
}

float getDisplayValueMaxRange(SlotAndSubchannelIndex slotAndSubchannelIndex, int displayValueIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDisplayValueMaxRange(subchannelIndex, displayValueIndex);
}

float getYtViewRate(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getYtViewRate(subchannelIndex);
}

uint8_t getChannelColor(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getChannelColor(subchannelIndex);
}

eez_err_t setChannelColor(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t color) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setChannelColor(subchannelIndex, color);
}

void getPowerStepValues(SlotAndSubchannelIndex slotAndSubchannelIndex, StepValues *stepValues) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->getPowerStepValues(subchannelIndex, stepValues);
}

void setPowerEncoderMode(SlotAndSubchannelIndex slotAndSubchannelIndex, EncoderMode encoderMode) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setPowerEncoderMode(subchannelIndex, encoderMode);
}

void resetChannelHistory(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->resetChannelHistory(subchannelIndex);
}

uint32_t getCurrentHistoryValuePosition(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getCurrentHistoryValuePosition(subchannelIndex);
}

void setChannelOperBits(SlotAndSubchannelIndex slotAndSubchannelIndex, int bitMask, bool on) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setChannelOperBits(subchannelIndex, bitMask, on);
}

void setChannelQuesBits(SlotAndSubchannelIndex slotAndSubchannelIndex, int bitMask, bool on) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setChannelQuesBits(subchannelIndex, bitMask, on);
}

#ifdef EEZ_PLATFORM_SIMULATOR
bool getLoadEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getLoadEnabled(subchannelIndex);
}
void setLoadEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex, bool state) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setLoadEnabled(subchannelIndex, state);
}
float getLoad(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getLoad(subchannelIndex);
}
void setLoad(SlotAndSubchannelIndex slotAndSubchannelIndex, float load) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setLoad(subchannelIndex, load);
}
float getVoltProgExt(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getVoltProgExt(subchannelIndex);
}
void setVoltProgExt(SlotAndSubchannelIndex slotAndSubchannelIndex, float value) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->setVoltProgExt(subchannelIndex, value);
}
#endif

void dumpDebugVariables(SlotAndSubchannelIndex slotAndSubchannelIndex, scpi_t *context) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->dumpDebugVariables(subchannelIndex, context);
}


////////////////////////////////////////////////////////////////////////////////
// Implemented only by MIO168.
////////////////////////////////////////////////////////////////////////////////

bool getDigitalInputData(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t &data, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDigitalInputData(subchannelIndex, data, err);
}

#ifdef EEZ_PLATFORM_SIMULATOR
bool setDigitalInputData(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t data, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setDigitalInputData(subchannelIndex, data, err);
}
#endif

bool getDigitalInputRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t pin, uint8_t &range, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDigitalInputRange(subchannelIndex, pin, range, err);
}

bool setDigitalInputRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t pin, uint8_t range, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setDigitalInputRange(subchannelIndex, pin, range, err);
}

bool getDigitalInputSpeed(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t pin, uint8_t &speed, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDigitalInputSpeed(subchannelIndex, pin, speed, err);
}

bool setDigitalInputSpeed(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t pin, uint8_t speed, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setDigitalInputSpeed(subchannelIndex, pin, speed, err);
}

bool getDigitalOutputData(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t &data, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDigitalOutputData(subchannelIndex, data, err);
}

bool setDigitalOutputData(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t data, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setDigitalOutputData(subchannelIndex, data, err);
}

bool getSourceMode(SlotAndSubchannelIndex slotAndSubchannelIndex, SourceMode &mode, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getSourceMode(subchannelIndex, mode, err);
}

bool setSourceMode(SlotAndSubchannelIndex slotAndSubchannelIndex, SourceMode mode, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setSourceMode(subchannelIndex, mode, err);
}

bool getSourceCurrentRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t &range, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getSourceCurrentRange(subchannelIndex, range, err);
}

bool setSourceCurrentRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t range, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setSourceCurrentRange(subchannelIndex, range, err);
}

bool getSourceVoltageRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t &range, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getSourceVoltageRange(subchannelIndex, range, err);
}

bool setSourceVoltageRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t range, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setSourceVoltageRange(subchannelIndex, range, err);
}

bool getMeasureMode(SlotAndSubchannelIndex slotAndSubchannelIndex, MeasureMode &mode, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getMeasureMode(subchannelIndex, mode, err);
}

bool setMeasureMode(SlotAndSubchannelIndex slotAndSubchannelIndex, MeasureMode mode, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setMeasureMode(subchannelIndex, mode, err);
}

bool getMeasureCurrentRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t &range, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getMeasureCurrentRange(subchannelIndex, range, err);
}

bool setMeasureCurrentRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t range, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setMeasureCurrentRange(subchannelIndex, range, err);
}

bool getMeasureVoltageRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t &range, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getMeasureVoltageRange(subchannelIndex, range, err);
}

bool setMeasureVoltageRange(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t range, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setMeasureVoltageRange(subchannelIndex, range, err);
}

bool getMeasureNPLC(SlotAndSubchannelIndex slotAndSubchannelIndex, float &nplc, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getMeasureNPLC(subchannelIndex, nplc, err);
}

bool setMeasureNPLC(SlotAndSubchannelIndex slotAndSubchannelIndex, float nplc, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setMeasureNPLC(subchannelIndex, nplc, err);
}

bool getMeasureAperture(SlotAndSubchannelIndex slotAndSubchannelIndex, float &aperture, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getMeasureAperture(subchannelIndex, aperture, err);
}

bool setMeasureAperture(SlotAndSubchannelIndex slotAndSubchannelIndex, float aperture, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setMeasureAperture(subchannelIndex, aperture, err);
}

bool getCurrent(SlotAndSubchannelIndex slotAndSubchannelIndex, float &value, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getCurrent(subchannelIndex, value, err);
}

bool setCurrent(SlotAndSubchannelIndex slotAndSubchannelIndex, float value, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setCurrent(subchannelIndex, value, err);
}

void getCurrentStepValues(SlotAndSubchannelIndex slotAndSubchannelIndex, StepValues *stepValues, bool calibrationMode) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel) {
        channel->getCurrentStepValues(stepValues, calibrationMode);
    } else {
        g_slots[slotIndex]->getCurrentStepValues(subchannelIndex, stepValues, calibrationMode);
    }
}

void setCurrentEncoderMode(SlotAndSubchannelIndex slotAndSubchannelIndex, EncoderMode encoderMode) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel) {
        channel->setCurrentEncoderMode(encoderMode);
    } else {
        g_slots[slotIndex]->setCurrentEncoderMode(subchannelIndex, encoderMode);
    }
}

float getCurrentResolution(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel) {
        return channel->getCurrentResolution(NAN);
    } else {
        return g_slots[slotIndex]->getCurrentResolution(subchannelIndex);
    }
}

float getCurrentMinValue(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getCurrentMinValue(subchannelIndex);
}

float getCurrentMaxValue(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getCurrentMaxValue(subchannelIndex);
}

bool getMeasuredVoltage(SlotAndSubchannelIndex slotAndSubchannelIndex, float &value, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel) {
        value = getUMonLast(slotAndSubchannelIndex);
        return true;
    } else {
        return g_slots[slotIndex]->getMeasuredVoltage(subchannelIndex, value, err);
    }
}

bool getMeasuredCurrent(SlotAndSubchannelIndex slotAndSubchannelIndex, float &value, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel) {
        value = getIMonLast(slotAndSubchannelIndex);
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

bool outputEnable(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable, int *err) {  // DCM220, DCM224, DCP405 and MIO168
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->outputEnable(subchannelIndex, enable, err);
}

int getNumFunctionGeneratorResources(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getNumFunctionGeneratorResources(subchannelIndex);
}

bool getTriggerMode(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, TriggerMode &mode, int *err) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getFunctionGeneratorResourceTriggerMode(subchannelIndex, resourceIndex, mode, err);
}

bool setTriggerMode(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, TriggerMode mode, int *err) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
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

bool getVoltage(SlotAndSubchannelIndex slotAndSubchannelIndex, float &value, int *err) {  // MIO168 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getVoltage(subchannelIndex, value, err);
}

bool setVoltage(SlotAndSubchannelIndex slotAndSubchannelIndex, float value, int *err) {  // MIO168 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setVoltage(subchannelIndex, value, err);
}

void getVoltageStepValues(SlotAndSubchannelIndex slotAndSubchannelIndex, StepValues *stepValues, bool calibrationMode) {  // MIO168 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel) {
        channel->getVoltageStepValues(stepValues, calibrationMode);
    } else {
        g_slots[slotIndex]->getVoltageStepValues(subchannelIndex, stepValues, calibrationMode);
    }
}

void setVoltageEncoderMode(SlotAndSubchannelIndex slotAndSubchannelIndex, EncoderMode encoderMode) {  // MIO168 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel) {
        channel->setVoltageEncoderMode(encoderMode);
    } else {
        g_slots[slotIndex]->setVoltageEncoderMode(subchannelIndex, encoderMode);
    }
}

float getVoltageResolution(SlotAndSubchannelIndex slotAndSubchannelIndex) {  // MIO168 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    PowerChannel *channel = PowerChannel::getBySlotIndex(slotAndSubchannelIndex);
    if (channel) {
        return channel->getVoltageResolution();
    } else {
        return g_slots[slotIndex]->getVoltageResolution(subchannelIndex);
    }
}

float getVoltageMinValue(SlotAndSubchannelIndex slotAndSubchannelIndex) {  // MIO168 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getVoltageMinValue(subchannelIndex);
}

float getVoltageMaxValue(SlotAndSubchannelIndex slotAndSubchannelIndex) {  // MIO168 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getVoltageMaxValue(subchannelIndex);
}

bool getSourcePwmFrequency(SlotAndSubchannelIndex slotAndSubchannelIndex, float &frequency, int *err) {  // DCM224 and MIO168
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
	return g_slots[slotIndex]->getSourcePwmFrequency(subchannelIndex, frequency, err);
}

bool setSourcePwmFrequency(SlotAndSubchannelIndex slotAndSubchannelIndex, float frequency, int *err) {  // DCM224 and MIO168
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
	return g_slots[slotIndex]->setSourcePwmFrequency(subchannelIndex, frequency, err);
}

bool getSourcePwmDuty(SlotAndSubchannelIndex slotAndSubchannelIndex, float &duty, int *err) {  // DCM224 and MIO168
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
	return g_slots[slotIndex]->getSourcePwmDuty(subchannelIndex, duty, err);
}

bool setSourcePwmDuty(SlotAndSubchannelIndex slotAndSubchannelIndex, float duty, int *err) {  // DCM224 and MIO168
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
	return g_slots[slotIndex]->setSourcePwmDuty(subchannelIndex, duty, err);
}

bool isOutputEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex) {  // DCM220, DCM224, DCP405 and MIO168
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isOutputEnabled(subchannelIndex);
}

bool isOutputEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex, bool &enabled, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isOutputEnabled(subchannelIndex, enabled, err);
}

bool isVoltageCalibrationExists(SlotAndSubchannelIndex slotAndSubchannelIndex) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isVoltageCalibrationExists(subchannelIndex);
}

bool isCurrentCalibrationExists(SlotAndSubchannelIndex slotAndSubchannelIndex) {  // general existence check (no current range)
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isCurrentCalibrationExists(subchannelIndex);
}

bool isCurrentCalibrationExists(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t currentRange) {  // DCM220, DCM224, DCP405 and MIO168
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isCurrentCalibrationExists(subchannelIndex, currentRange);
}

const char *getChannelLabel(SlotAndSubchannelIndex slotAndSubchannelIndex) {  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getChannelLabel(subchannelIndex);
}

const char *getDefaultChannelLabel(SlotAndSubchannelIndex slotAndSubchannelIndex) {  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDefaultChannelLabel(subchannelIndex);
}

const char *getChannelLabelOrDefault(SlotAndSubchannelIndex slotAndSubchannelIndex) {  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    const char *label = g_slots[slotIndex]->getChannelLabel(subchannelIndex);
    return (label && *label) ? label : g_slots[slotIndex]->getDefaultChannelLabel(subchannelIndex);
}

eez_err_t setChannelLabel(SlotAndSubchannelIndex slotAndSubchannelIndex, const char *label, int length) {  // DCM220, DCM224, DCP405, MIO168, MUX14D, PREL6 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setChannelLabel(subchannelIndex, label, length);
}

bool getCalibrationConfiguration(SlotAndSubchannelIndex slotAndSubchannelIndex, CalibrationConfiguration &calConf, int *err) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getCalibrationConfiguration(subchannelIndex, calConf, err);
}

bool setCalibrationConfiguration(SlotAndSubchannelIndex slotAndSubchannelIndex, const CalibrationConfiguration &calConf, int *err) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->setCalibrationConfiguration(subchannelIndex, calConf, err);
}

bool getCalibrationRemark(SlotAndSubchannelIndex slotAndSubchannelIndex, const char *&remark, int *err) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getCalibrationRemark(subchannelIndex, remark, err);
}

bool getCalibrationDate(SlotAndSubchannelIndex slotAndSubchannelIndex, uint32_t &date, int *err) {  // DCM220, DCM224, DCP405, MIO168 and SMX46
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getCalibrationDate(subchannelIndex, date, err);
}

bool isMicroAmperAllowedChannel(SlotAndSubchannelIndex slotAndSubchannelIndex) {  // DCM220, DCM224, DCP405 and MIO168
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isMicroAmperAllowed(subchannelIndex);
}

bool isAmperAllowedChannel(SlotAndSubchannelIndex slotAndSubchannelIndex) {  // DCM220, DCM224, DCP405 and MIO168
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isAmperAllowed(subchannelIndex);
}

bool isRouteOpen(SlotAndSubchannelIndex slotAndSubchannelIndex, bool &isRouteOpen, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isRouteOpen(subchannelIndex, isRouteOpen, err);
}

////////////////////////////////////////////////////////////////////////////////
// Function generator resource info.
////////////////////////////////////////////////////////////////////////////////

void getFunctionGeneratorAmplitudeInfo(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->getFunctionGeneratorAmplitudeInfo(subchannelIndex, resourceIndex, resourceType, min, max, stepValues);
}

void getFunctionGeneratorFrequencyInfo(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, float &min, float &max, StepValues *stepValues) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->getFunctionGeneratorFrequencyInfo(subchannelIndex, resourceIndex, min, max, stepValues);
}

const char *getFunctionGeneratorResourceLabel(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getFunctionGeneratorResourceLabel(subchannelIndex, resourceIndex);
}

FunctionGeneratorResourceType getFunctionGeneratorResourceType(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getFunctionGeneratorResourceType(subchannelIndex, resourceIndex);
}

////////////////////////////////////////////////////////////////////////////////
// Calibration (per subchannel).
////////////////////////////////////////////////////////////////////////////////

bool loadChannelCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->loadChannelCalibration(subchannelIndex, err);
}

bool saveChannelCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->saveChannelCalibration(subchannelIndex, err);
}

void enableVoltageCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->enableVoltageCalibration(subchannelIndex, enable);
}

void enableCurrentCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enable) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->enableCurrentCalibration(subchannelIndex, enable);
}

bool isVoltageCalibrationEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isVoltageCalibrationEnabled(subchannelIndex);
}

bool isCurrentCalibrationEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isCurrentCalibrationEnabled(subchannelIndex);
}

void getDefaultCalibrationPoints(SlotAndSubchannelIndex slotAndSubchannelIndex, CalibrationValueType type, unsigned int &numPoints, float *&points) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->getDefaultCalibrationPoints(subchannelIndex, type, numPoints, points);
}

bool calibrationReadAdcValue(SlotAndSubchannelIndex slotAndSubchannelIndex, float &adcValue, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->calibrationReadAdcValue(subchannelIndex, adcValue, err);
}

bool calibrationMeasure(SlotAndSubchannelIndex slotAndSubchannelIndex, float &measuredValue, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->calibrationMeasure(subchannelIndex, measuredValue, err);
}

CalibrationValueType getCalibrationValueType(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getCalibrationValueType(subchannelIndex);
}

bool isCalibrationValueSource(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isCalibrationValueSource(subchannelIndex);
}

void initChannelCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->initChannelCalibration(subchannelIndex);
}

void startChannelCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->startChannelCalibration(subchannelIndex);
}

void stopChannelCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    g_slots[slotIndex]->stopChannelCalibration(subchannelIndex);
}

unsigned int getMaxCalibrationPoints(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getMaxCalibrationPoints(subchannelIndex);
}

bool isConstantVoltageMode(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isConstantVoltageMode(subchannelIndex);
}

const char *getCalibrationValueRangeDescription(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getCalibrationValueRangeDescription(subchannelIndex);
}

////////////////////////////////////////////////////////////////////////////////
// Dlog resources (per subchannel) and dlog start/stop (per slot).
////////////////////////////////////////////////////////////////////////////////

int getNumDlogResources(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getNumDlogResources(subchannelIndex);
}

DlogResourceType getDlogResourceType(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceType(subchannelIndex, resourceIndex);
}

dlog_file::DataType getDlogResourceDataType(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceDataType(subchannelIndex, resourceIndex);
}

double getDlogResourceTransformOffset(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceTransformOffset(subchannelIndex, resourceIndex);
}

double getDlogResourceTransformScale(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceTransformScale(subchannelIndex, resourceIndex);
}

const char *getDlogResourceLabel(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceLabel(subchannelIndex, resourceIndex);
}

float getDlogResourceMinPeriod(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDlogResourceMinPeriod(subchannelIndex, resourceIndex);
}

bool isDlogPeriodAllowed(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, float period) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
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

size_t getChannelLabelMaxLength(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getChannelLabelMaxLength(subchannelIndex);
}

bool isValidSubchannelIndex(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->isValidSubchannelIndex(subchannelIndex);
}

eez_err_t getChannelLabel(SlotAndSubchannelIndex slotAndSubchannelIndex, const char *&label) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getChannelLabel(subchannelIndex, label);
}

eez_err_t getChannelColor(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t &color) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getChannelColor(subchannelIndex, color);
}

bool getRelayCycles(SlotAndSubchannelIndex slotAndSubchannelIndex, uint32_t &relayCycles, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getRelayCycles(subchannelIndex, relayCycles, err);
}

size_t getChannelPinLabelMaxLength(SlotAndSubchannelIndex slotAndSubchannelIndex, int pin) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getChannelPinLabelMaxLength(subchannelIndex, pin);
}

const char *getDefaultChannelPinLabel(SlotAndSubchannelIndex slotAndSubchannelIndex, int pin) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getDefaultChannelPinLabel(subchannelIndex, pin);
}

eez_err_t getChannelPinLabel(SlotAndSubchannelIndex slotAndSubchannelIndex, int pin, const char *&label) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    return g_slots[slotIndex]->getChannelPinLabel(subchannelIndex, pin, label);
}

eez_err_t setChannelPinLabel(SlotAndSubchannelIndex slotAndSubchannelIndex, int pin, const char *label, int length) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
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

void resetPowerChannelProfileToDefaults(SlotAndSubchannelIndex slotAndSubchannelIndex, int powerChannelIndex, uint8_t *buffer) {
    g_slots[slotAndSubchannelIndex.slotIndex]->resetPowerChannelProfileToDefaults(powerChannelIndex, buffer);
}

void getPowerChannelProfileParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int powerChannelIndex, uint8_t *buffer) {
    g_slots[slotAndSubchannelIndex.slotIndex]->getPowerChannelProfileParameters(powerChannelIndex, buffer);
}

void setPowerChannelProfileParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int powerChannelIndex, uint8_t *buffer, bool mismatch, int recallOptions, int &numTrackingChannels) {
    g_slots[slotAndSubchannelIndex.slotIndex]->setPowerChannelProfileParameters(powerChannelIndex, buffer, mismatch, recallOptions, numTrackingChannels);
}

bool testAutoRecallValuesMatch(SlotAndSubchannelIndex slotAndSubchannelIndex, uint8_t *bufferRecall, uint8_t *bufferDefault) {
    return g_slots[slotAndSubchannelIndex.slotIndex]->testAutoRecallValuesMatch(bufferRecall, bufferDefault);
}

float getMaxTemperature(int slotIndex) {
    return g_slots[slotIndex]->getMaxTemperature();
}

bool measureTemperature(SlotAndSubchannelIndex slotAndSubchannelIndex, float &temperature, int *err) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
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
