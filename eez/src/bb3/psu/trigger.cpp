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

#include <bb3/psu/psu.h>

#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/io_pins.h>
#include <bb3/psu/list_program.h>
#include <bb3/psu/persist_conf.h>
#include <bb3/psu/profile.h>
#include <bb3/psu/ramp.h>
#include <bb3/function_generator.h>
#include <bb3/dib-generic/dib-generic.h>
#include <bb3/dib-generic/dib-channel.h>

#include <bb3p-dib-module.h>
#include <bb3/psu/trigger.h>
#include <bb3/scpi/regs.h>
#include <bb3/system.h>

#include <bb3/psu/dlog_record.h>

namespace eez {
namespace psu {
namespace trigger {

Source g_triggerSource;
float g_triggerDelay;
bool g_triggerContinuousInitializationEnabled;
bool g_triggerInitiateAll;

static State g_state;
static uint32_t g_triggeredTime;

bool g_triggerInProgress[CH_MAX];

// DIB modules have outputs in a non-fixed trigger mode that were started by
// this trigger. Like the function generator, they run until ABORt.
static bool g_dibModulesActive;

static uint8_t toDibTriggerState(State state) {
    switch (state) {
    case STATE_INITIATED: return BB3P_TRIGGER_STATE_INITIATED;
    case STATE_TRIGGERED: return BB3P_TRIGGER_STATE_TRIGGERED;
    case STATE_EXECUTING: return BB3P_TRIGGER_STATE_EXECUTING;
    default: return BB3P_TRIGGER_STATE_IDLE;
    }
}

void setState(State newState) {
    if (g_state != newState) {
        if (newState == STATE_INITIATED) {
            for (int i = 0; i < CH_NUM; ++i) {
                int slotIndex, subchannelIndex;
                channel_dispatcher::getChannelAddressFromPowerChannelIndex(i, slotIndex, subchannelIndex);
                channel_dispatcher::setChannelOperBits(ChannelAddress{slotIndex, subchannelIndex}, OPER_ISUM_TRIG, true);
            }
        }

        if (g_state == STATE_INITIATED) {
            for (int i = 0; i < CH_NUM; ++i) {
                int slotIndex, subchannelIndex;
                channel_dispatcher::getChannelAddressFromPowerChannelIndex(i, slotIndex, subchannelIndex);
                channel_dispatcher::setChannelOperBits(ChannelAddress{slotIndex, subchannelIndex}, OPER_ISUM_TRIG, false);
            }
        }

        g_state = newState;

        dib_generic::setTriggerState(toDibTriggerState(newState));
    }
}

void reset() {
	abort();

    g_triggerDelay = trigger::DELAY_DEFAULT;
    setSource(trigger::SOURCE_IMMEDIATE);
    g_triggerContinuousInitializationEnabled = 0;
    g_triggerInitiateAll = 1;

    setState(STATE_IDLE);
}

void init() {
    setState(STATE_IDLE);

    if (g_triggerContinuousInitializationEnabled) {
        initiate();
    }
}

void setDelay(float delay) {
    g_triggerDelay = delay;
}

void setSource(Source triggerSource) {
    g_triggerSource = triggerSource;

    if (triggerSource == trigger::SOURCE_PIN1) {
        if (io_pins::g_ioPins[0].function != io_pins::FUNCTION_SYSTRIG) {
            io_pins::setPinFunction(0, io_pins::FUNCTION_SYSTRIG);
        }
    } else if (triggerSource == trigger::SOURCE_PIN2) {
        if (io_pins::g_ioPins[1].function != io_pins::FUNCTION_SYSTRIG) {
            io_pins::setPinFunction(1, io_pins::FUNCTION_SYSTRIG);
        }
    } else {
        if (io_pins::g_ioPins[0].function == io_pins::FUNCTION_SYSTRIG) {
            io_pins::setPinFunction(0, io_pins::FUNCTION_NONE);
        } else if (io_pins::g_ioPins[1].function == io_pins::FUNCTION_SYSTRIG) {
            io_pins::setPinFunction(1, io_pins::FUNCTION_NONE);
        }
    }
}

void check(uint32_t currentTime) {
    if (currentTime - g_triggeredTime > g_triggerDelay * 1000L) {
        startImmediately();
    }
}

bool isSeqInitiated(Source source) {
    return g_triggerSource == source && g_state == STATE_INITIATED;

}

bool isDlogInitiated(Source source) {
    return dlog_record::g_recordingParameters.triggerSource == source && dlog_record::isInitiated();

}

bool isInitiated(Source source) {
    return isSeqInitiated(source) || isDlogInitiated(source);
}

int generateTrigger(Source source, bool checkImmediatelly) {
    bool seqInitiated = isSeqInitiated(source);
    bool dlogInitiated = isDlogInitiated(source);

    if (!seqInitiated && !dlogInitiated) {
        return SCPI_ERROR_TRIGGER_IGNORED;
    }

    if (dlogInitiated) {
        dlog_record::triggerGenerated();
    }

    if (seqInitiated) {
        setState(STATE_TRIGGERED);

        g_triggeredTime = millis();

        if (checkImmediatelly) {
            check(g_triggeredTime);
        }
    }

    return SCPI_RES_OK;
}

bool isTriggerFinishedOnAllChannels() {
    for (int i = 0; i < CH_NUM; ++i) {
        if (g_triggerInProgress[i]) {
            return false;
        }
    }
    return true;
}

void triggerFinished() {
    if (g_triggerContinuousInitializationEnabled) {
        setState(STATE_INITIATED);
    } else {
        setState(STATE_IDLE);
    }
}

void onTriggerFinished(ChannelAddress channelAddress) {
    if (channel_dispatcher::getVoltageTriggerMode(channelAddress) == TRIGGER_MODE_LIST) {
        int err;

        switch (channel_dispatcher::getTriggerOnListStop(channelAddress)) {
        case TRIGGER_ON_LIST_STOP_OUTPUT_OFF:
            channel_dispatcher::setVoltage(channelAddress, 0);
            channel_dispatcher::setCurrent(channelAddress, 0);
            channel_dispatcher::outputEnable(channelAddress, false, nullptr);
            break;
        case TRIGGER_ON_LIST_STOP_SET_TO_FIRST_STEP:
            if (!channel_dispatcher::setListValue(channelAddress, 0, &err)) {
                generateError(err);
            }
            break;
        case TRIGGER_ON_LIST_STOP_SET_TO_LAST_STEP:
            if (!channel_dispatcher::setListValue(channelAddress, channel_dispatcher::maxListsSize(channelAddress) - 1, &err)) {
                generateError(err);
            }
            break;
        case TRIGGER_ON_LIST_STOP_STANDBY:
            channel_dispatcher::setVoltage(channelAddress, 0);
            channel_dispatcher::setCurrent(channelAddress, 0);
            channel_dispatcher::outputEnable(channelAddress, false, nullptr);
            changePowerState(false);
            break;
        }
    }
}

void setTriggerFinished(ChannelAddress channelAddress) {
    int powerChannelIndex = channel_dispatcher::getPowerChannelIndex(channelAddress);
    if (powerChannelIndex < 2 && (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        g_triggerInProgress[0] = false;
        g_triggerInProgress[1] = false;
    } else if (channel_dispatcher::isTrackingEnabled(channelAddress)) {
        for (int i = 0; i < CH_NUM; ++i) {
            int si, ssi;
            channel_dispatcher::getChannelAddressFromPowerChannelIndex(i, si, ssi);
            if (channel_dispatcher::isTrackingEnabled(ChannelAddress{si, ssi})) {
                g_triggerInProgress[i] = false;
            }
        }
    } else {
        g_triggerInProgress[powerChannelIndex] = false;
    }

    onTriggerFinished(channelAddress);

    if (isTriggerFinishedOnAllChannels() && !function_generator::isActive() && !g_dibModulesActive) {
        triggerFinished();
    }
}

int checkTrigger() {
    bool onlyFixed = true;
    
    bool trackingChannelsChecked = false;

    for (int i = 0; i < CH_NUM; ++i) {
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(i, slotIndex, subchannelIndex);
        ChannelAddress channelAddress{slotIndex, subchannelIndex};

        if (!channel_dispatcher::isChannelOk(channelAddress)) {
            continue;
        }

        PowerChannel &powerChannel = PowerChannel::get(i);
        if (powerChannel.isModuleOwned()) {
            // the module checks its channel (dib_generic::getTriggerError),
            // except the lists, they are kept on BB3+
            auto &genericChannel = (dib_generic::GenericPowerChannel &)powerChannel;
            if (genericChannel.moduleTriggerMode[0] == TRIGGER_MODE_LIST) {
                if (channel_dispatcher::isListEmpty(channelAddress)) {
                    g_errorPowerChannelIndex = i;
                    return SCPI_ERROR_LIST_IS_EMPTY;
                }

                if (!channel_dispatcher::areListLengthsEquivalent(channelAddress)) {
                    return SCPI_ERROR_LIST_LENGTHS_NOT_EQUIVALENT;
                }

                int err = list::checkLimits(i);
                if (err) {
                    return err;
                }
            }
            continue;
        }

        if (channel_dispatcher::isTripped(channelAddress, g_errorPowerChannelIndex)) {
            return SCPI_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION;
        }

        if (!persist_conf::devConf.outputProtectionMeasureDisabled && channel_dispatcher::isErrorInputVoltageDetectedWhenChannellIsOff(channelAddress, g_errorPowerChannelIndex)) {
            return SCPI_ERROR_EXTERNAL_VOLTAGE_ON_CH1_DETECTED + g_errorPowerChannelIndex;
        }

        if (i == 1 && (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL || channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES)) {
            continue;
        }

        if (channel_dispatcher::isTrackingEnabled(channelAddress)) {
            if (trackingChannelsChecked) {
                continue;
            }
            trackingChannelsChecked = true;
        }

        if (channel_dispatcher::getVoltageTriggerMode(channelAddress) != channel_dispatcher::getCurrentTriggerMode(channelAddress)) {
            return SCPI_ERROR_INCOMPATIBLE_TRANSIENT_MODES;
        }

        if (channel_dispatcher::getVoltageTriggerMode(channelAddress) != TRIGGER_MODE_FIXED) {
            if (channel_dispatcher::isRemoteProgrammingEnabled(channelAddress)) {
                return SCPI_ERROR_CANNOT_INIT_TRIGGER_WHILE_RPROG_IS_ENABLED;
            }

            if (channel_dispatcher::getVoltageTriggerMode(channelAddress) == TRIGGER_MODE_LIST) {
                if (channel_dispatcher::isListEmpty(channelAddress)) {
                    g_errorPowerChannelIndex = i;
                    return SCPI_ERROR_LIST_IS_EMPTY;
                }

                if (!channel_dispatcher::areListLengthsEquivalent(channelAddress)) {
                    return SCPI_ERROR_LIST_LENGTHS_NOT_EQUIVALENT;
                }

                int err = list::checkLimits(i);
                if (err) {
                    return err;
                }
            } else if (channel_dispatcher::getVoltageTriggerMode(channelAddress) == TRIGGER_MODE_STEP) {
                float uTriggerLevel = channel_dispatcher::getUValue(channelAddress)->triggerLevel;
                float iTriggerLevel = channel_dispatcher::getIValue(channelAddress)->triggerLevel;

                if (channel_dispatcher::isVoltageLimitExceeded(channelAddress, uTriggerLevel)) {
                    g_errorPowerChannelIndex = i;
                    return SCPI_ERROR_VOLTAGE_LIMIT_EXCEEDED;
                }

                if (channel_dispatcher::isCurrentLimitExceeded(channelAddress, iTriggerLevel)) {
                    g_errorPowerChannelIndex = i;
                    return SCPI_ERROR_CURRENT_LIMIT_EXCEEDED;
                }

                int err;
                if (channel_dispatcher::isPowerLimitExceeded(channelAddress, uTriggerLevel, iTriggerLevel, &err)) {
                    g_errorPowerChannelIndex = i;
                    return err;
                }
            } else if (channel_dispatcher::getVoltageTriggerMode(channelAddress) == TRIGGER_MODE_FUNCTION_GENERATOR) {
                int err = function_generator::checkLimits(i);
                if (err) {
                    return err;
                }
            }

            onlyFixed = false;
        }
    }

    int dibErr = dib_generic::getTriggerError();
    if (dibErr) {
        return dibErr;
    }

    if (function_generator::getNumChannelsInFunctionGeneratorTriggerMode() > 0) {
        onlyFixed = false;
    }

    if (dib_generic::isTriggerArmed()) {
        onlyFixed = false;
    }

    if (onlyFixed) {
        return SCPI_ERROR_CANNOT_INITIATE_WHILE_IN_FIXED_MODE;
    }

    return 0;
}

int startImmediately() {
    int err = checkTrigger();
    if (err) {
        return err;
    }

    g_dibModulesActive = dib_generic::isTriggerArmed();
    setState(STATE_EXECUTING);
    for (int i = 0; i < CH_NUM; ++i) {
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(i, slotIndex, subchannelIndex);
        ChannelAddress channelAddress{slotIndex, subchannelIndex};
        // the module owned channels are executed by the module
        if (channel_dispatcher::isChannelOk(channelAddress) && !PowerChannel::get(i).isModuleOwned()) {
            g_triggerInProgress[i] = true;
        }
    }

    io_pins::onTrigger();

    if (!isPsuThread()) {
    	sendMessageToPsu(PSU_MESSAGE_TRIGGER_START_IMMEDIATELY, 0, 0);
    } else {
        startImmediatelyInPsuThread();
    }

    return SCPI_RES_OK;
}

void startImmediatelyInPsuThread() {
    bool trackingChannelsStarted = false;

	function_generator::executionStart();

    for (int i = 0; i < CH_NUM; ++i) {
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(i, slotIndex, subchannelIndex);
        ChannelAddress channelAddress{slotIndex, subchannelIndex};

        if (!channel_dispatcher::isChannelOk(channelAddress) || PowerChannel::get(i).isModuleOwned()) {
            continue;
        }

        if (i == 1 && (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL || channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES)) {
            continue;
        }

        if (channel_dispatcher::isTrackingEnabled(channelAddress)) {
            if (trackingChannelsStarted) {
                continue;
            }
            trackingChannelsStarted = true;
        }

        if (channel_dispatcher::getVoltageTriggerMode(channelAddress) == TRIGGER_MODE_LIST) {
            channel_dispatcher::executionStartList(channelAddress);

            if (list::isActive()) {
                channel_dispatcher::outputEnableOnNextSync(channelAddress, channel_dispatcher::getTriggerOutputState(channelAddress));
            }
        } else if (channel_dispatcher::getVoltageTriggerMode(channelAddress) == TRIGGER_MODE_STEP) {
            ramp::executionStart(channelAddress);
            channel_dispatcher::outputEnableOnNextSync(channelAddress, channel_dispatcher::getTriggerOutputState(channelAddress));
        } else if (channel_dispatcher::getVoltageTriggerMode(channelAddress) == TRIGGER_MODE_FUNCTION_GENERATOR) {
            channel_dispatcher::outputEnableOnNextSync(channelAddress, channel_dispatcher::getTriggerOutputState(channelAddress));
        } else {
            setTriggerFinished(channelAddress);
        }
    }

    channel_dispatcher::syncOutputEnable();
}

int initiate() {
    int err = checkTrigger();
    if (err) {
        return err;
    }

    setState(STATE_INITIATED);

    if (g_triggerSource == SOURCE_IMMEDIATE) {
        return trigger::generateTrigger(trigger::SOURCE_IMMEDIATE);
    }

    return SCPI_RES_OK;
}

int enableInitiateContinuous(bool enable) {
    g_triggerContinuousInitializationEnabled = enable;
    if (enable) {
        return initiate();
    } else {
        return SCPI_RES_OK;
    }
}

void enableInitiateAll(bool enable) {
    g_triggerInitiateAll = enable;
}

State getState() {
	return g_state;
}

bool isIdle() {
    return g_state == STATE_IDLE;
}

bool isInitiated() {
    return g_state == STATE_INITIATED;
}

bool isTriggered() {
    return g_state == STATE_TRIGGERED;
}

bool isActive() {
    return list::isActive() || ramp::isActive() || function_generator::isActive() || g_dibModulesActive;
}

void abort() {
    if (!isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_TRIGGER_ABORT, 0, 0);
    } else {
        list::abort();
        ramp::abort();
        function_generator::abort();
        g_dibModulesActive = false;

        bool sync = false;
        for (int i = 0; i < CH_NUM; ++i) {
            int slotIndex, subchannelIndex;
            channel_dispatcher::getChannelAddressFromPowerChannelIndex(i, slotIndex, subchannelIndex);
            ChannelAddress channelAddress{slotIndex, subchannelIndex};
            if ((channel_dispatcher::getVoltageTriggerMode(channelAddress) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(channelAddress) != TRIGGER_MODE_FIXED) && channel_dispatcher::isOutputEnabled(channelAddress)) {
                channel_dispatcher::outputEnableOnNextSync(channelAddress, false);
                sync = true;
            }
        }
        if (sync) {
            channel_dispatcher::syncOutputEnable();
        }
        
        setState(STATE_IDLE);
    }
}

// The modules finished the execution: the list stop STANDBY of the module
// owned channels is done by BB3+.
static void onDibModulesFinished() {
    for (int i = 0; i < CH_NUM; ++i) {
        PowerChannel &powerChannel = PowerChannel::get(i);
        if (powerChannel.isModuleOwned()) {
            auto &genericChannel = (dib_generic::GenericPowerChannel &)powerChannel;
            if (genericChannel.moduleTriggerMode[0] == TRIGGER_MODE_LIST && powerChannel.flags.triggerOnListStop == TRIGGER_ON_LIST_STOP_STANDBY) {
                changePowerState(false);
                return;
            }
        }
    }
}

void tick() {
    if (g_state == STATE_TRIGGERED) {
        check(millis());
    }

    if (g_state == STATE_EXECUTING && g_dibModulesActive && dib_generic::isTriggerExecutionFinished()) {
        g_dibModulesActive = false;
        onDibModulesFinished();
        if (isTriggerFinishedOnAllChannels() && !function_generator::isActive()) {
            triggerFinished();
        }
    }
}

} // namespace trigger
} // namespace psu
} // namespace eez
