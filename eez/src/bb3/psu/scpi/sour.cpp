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
#include <bb3/psu/profile.h>
#include <bb3/psu/scpi/psu.h>
#include <bb3/psu/trigger.h>

#include <bb3/function_generator.h>

#define I_STATE 1
#define P_STATE 2
#define U_STATE 3

using namespace eez::function_generator;

namespace eez {
namespace psu {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

static scpi_result_t set_step(scpi_t *context, ChannelAddress channelAddress, bool isVoltage, float min_value, float max_value,
                              float def, _scpi_unit_t unit) {
    scpi_number_t step_param;
    if (!SCPI_ParamNumber(context, scpi_special_numbers_def, &step_param, true)) {
        return SCPI_RES_ERR;
    }

    float step;

    if (step_param.special) {
        if (step_param.content.tag == SCPI_NUM_DEF) {
            step = def;
        } else {
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return SCPI_RES_ERR;
        }
    } else {
        if (step_param.unit != SCPI_UNIT_NONE && step_param.unit != unit) {
            SCPI_ErrorPush(context, SCPI_ERROR_INVALID_SUFFIX);
            return SCPI_RES_ERR;
        }

        step = (float)step_param.content.value;
        if (step < min_value || step > max_value) {
            SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
            return SCPI_RES_ERR;
        }
    }

    if (isVoltage) {
        channel_dispatcher::setVoltageStepRaw(channelAddress, step);
    } else {
        channel_dispatcher::setCurrentStepRaw(channelAddress, step);
    }

    return SCPI_RES_OK;
}

scpi_result_t get_source_value(scpi_t *context, Unit unit, float value, float min, float max, float def) {
    int32_t spec;
    if (!SCPI_ParamChoice(context, scpi_special_numbers_def, &spec, false)) {
        if (SCPI_ParamErrorOccurred(context)) {
            return SCPI_RES_ERR;
        }
    } else {
        if (spec == SCPI_NUM_MIN) {
            value = min;
        } else if (spec == SCPI_NUM_MAX) {
            value = max;
        } else if (spec == SCPI_NUM_DEF) {
            value = def;
        } else {
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return SCPI_RES_ERR;
        }
    }

    return result_float(context, value, unit);
}

static scpi_result_t get_source_value(scpi_t *context, Unit unit, float value, float def) {
    int32_t spec;
    if (!SCPI_ParamChoice(context, scpi_special_numbers_def, &spec, false)) {
        if (SCPI_ParamErrorOccurred(context)) {
            return SCPI_RES_ERR;
        }
    } else {
        if (spec == SCPI_NUM_DEF) {
            value = def;
        } else {
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return SCPI_RES_ERR;
        }
    }

    return result_float(context, value, unit);
}

scpi_result_t get_delay(scpi_t *context, float delay) {
    SCPI_ResultFloat(context, delay);

    return SCPI_RES_OK;
}

scpi_result_t get_state(scpi_t *context, int slotIndex, int subchannelIndex, int type) {
    switch (type) {
    case I_STATE:
        SCPI_ResultBool(context, channel_dispatcher::getOcpState(ChannelAddress{(uint8_t)slotIndex, (uint8_t)subchannelIndex}));
        break;
    case P_STATE:
        SCPI_ResultBool(context, channel_dispatcher::getOppState(ChannelAddress{(uint8_t)slotIndex, (uint8_t)subchannelIndex}));
        break;
    default:
        SCPI_ResultBool(context, channel_dispatcher::getOvpState(ChannelAddress{(uint8_t)slotIndex, (uint8_t)subchannelIndex}));
        break;
    }

    return SCPI_RES_OK;
}

scpi_result_t get_tripped(scpi_t *context, bool tripped) {
    SCPI_ResultBool(context, tripped);

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_sourceCurrentLevelImmediateAmplitude(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        if (!checkPowerChannel(context, channel_dispatcher::getPowerChannelIndex(channelAddress))) {
            return SCPI_RES_ERR;
        }
    }

    float current;
    if (!get_current_param(context, current, channelAddress, channel_dispatcher::isPowerChannel(channelAddress) ? channel_dispatcher::getIValue(channelAddress) : nullptr)) {
        return SCPI_RES_ERR;
    }


    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        if (channel_dispatcher::getCurrentTriggerMode(channelAddress) != TRIGGER_MODE_FIXED && !trigger::isIdle()) {
            SCPI_ErrorPush(context, SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
            return SCPI_RES_ERR;
        }

        if (channel_dispatcher::isCurrentLimitExceeded(channelAddress, current)) {
            SCPI_ErrorPush(context, SCPI_ERROR_CURRENT_LIMIT_EXCEEDED);
            return SCPI_RES_ERR;
        }

        int err;
        if (channel_dispatcher::isPowerLimitExceeded(channelAddress, channel_dispatcher::getUSet(channelAddress), current, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }

        channel_dispatcher::setCurrent(channelAddress, current);
    } else {
        int err;
        if (!channel_dispatcher::setCurrent(channelAddress, current, &err)) {
            SCPI_ErrorPush(context, err);
        }
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentLevelImmediateAmplitudeQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        if (!checkPowerChannel(context, channel_dispatcher::getPowerChannelIndex(channelAddress))) {
            return SCPI_RES_ERR;
        }
    }

    delay(10000);

    float value;

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        value = channel_dispatcher::getISet(channelAddress);
    } else {
        int err;
        if (!channel_dispatcher::getCurrent(channelAddress, value, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }        
    }

    return get_source_value(context, UNIT_AMPER, value,
        channel_dispatcher::getIMin(channelAddress),
        channel_dispatcher::getIMax(channelAddress),
        channel_dispatcher::getIDef(channelAddress));
}

scpi_result_t scpi_cmd_sourceVoltageLevelImmediateAmplitude(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        if (!checkPowerChannel(context, channel_dispatcher::getPowerChannelIndex(channelAddress))) {
            return SCPI_RES_ERR;
        }
    }

    float voltage;
    if (!get_voltage_param(context, voltage, channelAddress, channel_dispatcher::isPowerChannel(channelAddress) ? channel_dispatcher::getUValue(channelAddress) : nullptr)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        if (channel_dispatcher::getVoltageTriggerMode(channelAddress) != TRIGGER_MODE_FIXED && !trigger::isIdle()) {
            SCPI_ErrorPush(context, SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
            return SCPI_RES_ERR;
        }

        if (channel_dispatcher::isRemoteProgrammingEnabled(channelAddress)) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }

        if (channel_dispatcher::isVoltageLimitExceeded(channelAddress, voltage)) {
            SCPI_ErrorPush(context, SCPI_ERROR_VOLTAGE_LIMIT_EXCEEDED);
            return SCPI_RES_ERR;
        }

        int err;
        if (channel_dispatcher::isPowerLimitExceeded(channelAddress, voltage, channel_dispatcher::getISet(channelAddress), &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }

        channel_dispatcher::setVoltage(channelAddress, voltage);
    } else {
        int err;
        if (!channel_dispatcher::setVoltage(channelAddress, voltage, &err)) {
            SCPI_ErrorPush(context, err);
        }
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageLevelImmediateAmplitudeQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        if (!checkPowerChannel(context, channel_dispatcher::getPowerChannelIndex(channelAddress))) {
            return SCPI_RES_ERR;
        }
    }

    float value;

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        if (channel_dispatcher::isRemoteProgrammingEnabled(channelAddress)) {
            value = channel_dispatcher::getUMonDac(channelAddress);
        } else {
            value = channel_dispatcher::getUSet(channelAddress);
        }
    } else {
        int err;
        if (!channel_dispatcher::getVoltage(channelAddress, value, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }        
    }

    return get_source_value(context, UNIT_VOLT, value,
        channel_dispatcher::getUMin(channelAddress),
        channel_dispatcher::getUMax(channelAddress),
        channel_dispatcher::getUDef(channelAddress));
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_sourceCurrentLevelImmediateStepIncrement(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return set_step(context, channelAddress, false, channel_dispatcher::getChannelParams(channelAddress)->I_MIN_STEP, channel_dispatcher::getChannelParams(channelAddress)->I_MAX_STEP, channel_dispatcher::getChannelParams(channelAddress)->I_DEF_STEP, SCPI_UNIT_AMPER);
}

scpi_result_t scpi_cmd_sourceCurrentLevelImmediateStepIncrementQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_AMPER, channel_dispatcher::getCurrentStep(channelAddress), channel_dispatcher::getChannelParams(channelAddress)->I_DEF_STEP);
}

scpi_result_t scpi_cmd_sourceVoltageLevelImmediateStepIncrement(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return set_step(context, channelAddress, true, channel_dispatcher::getChannelParams(channelAddress)->U_MIN_STEP, channel_dispatcher::getChannelParams(channelAddress)->U_MAX_STEP, channel_dispatcher::getChannelParams(channelAddress)->U_DEF_STEP, SCPI_UNIT_VOLT);
}

scpi_result_t scpi_cmd_sourceVoltageLevelImmediateStepIncrementQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_VOLT, channel_dispatcher::getVoltageStep(channelAddress), channel_dispatcher::getChannelParams(channelAddress)->U_DEF_STEP);
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_sourceCurrentProtectionDelayTime(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    float delay;
    if (!get_duration_param(context, delay, channel_dispatcher::getChannelParams(channelAddress)->OCP_MIN_DELAY, channel_dispatcher::getChannelParams(channelAddress)->OCP_MAX_DELAY, channel_dispatcher::getChannelParams(channelAddress)->OCP_DEFAULT_DELAY)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOcpDelay(channelAddress, delay);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentProtectionDelayTimeQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_delay(context, channel_dispatcher::getOcpDelay(channelAddress));
}

scpi_result_t scpi_cmd_sourceCurrentProtectionState(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    bool state;
    if (!SCPI_ParamBool(context, &state, TRUE)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOcpState(channelAddress, state);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentProtectionStateQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;

    return get_state(context, slotIndex, subchannelIndex, I_STATE);
}

scpi_result_t scpi_cmd_sourceCurrentProtectionTrippedQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_tripped(context, channel_dispatcher::isOcpTripped(channelAddress));
}

scpi_result_t scpi_cmd_sourcePowerProtectionLevel(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    float power;
    if (!get_power_param(context, power, channel_dispatcher::getOppMinLevel(channelAddress),
                         channel_dispatcher::getOppMaxLevel(channelAddress),
                         channel_dispatcher::getOppDefaultLevel(channelAddress))) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOppLevel(channelAddress, power);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePowerProtectionLevelQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_WATT, channel_dispatcher::getPowerProtectionLevel(channelAddress),
        channel_dispatcher::getOppMinLevel(channelAddress),
        channel_dispatcher::getOppMaxLevel(channelAddress),
        channel_dispatcher::getOppDefaultLevel(channelAddress)
    );
}

scpi_result_t scpi_cmd_sourcePowerProtectionDelayTime(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    float delay;
    if (!get_duration_param(context, delay, channel_dispatcher::getChannelParams(channelAddress)->OPP_MIN_DELAY, channel_dispatcher::getChannelParams(channelAddress)->OPP_MAX_DELAY, channel_dispatcher::getChannelParams(channelAddress)->OPP_DEFAULT_DELAY)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOppDelay(channelAddress, delay);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePowerProtectionDelayTimeQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_delay(context, channel_dispatcher::getOppDelay(channelAddress));
}

scpi_result_t scpi_cmd_sourcePowerProtectionState(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    bool state;
    if (!SCPI_ParamBool(context, &state, TRUE)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOppState(channelAddress, state);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePowerProtectionStateQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;

    return get_state(context, slotIndex, subchannelIndex, P_STATE);
}

scpi_result_t scpi_cmd_sourcePowerProtectionTrippedQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_tripped(context, channel_dispatcher::isOppTripped(channelAddress));
}

scpi_result_t scpi_cmd_sourceVoltageProtectionLevel(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    float voltage;
    if (!get_voltage_protection_level_param(
        context, 
        voltage, 
        channel_dispatcher::getUSet(channelAddress),
        channel_dispatcher::getUMax(channelAddress),
        channel_dispatcher::getUMaxOvpLevel(channelAddress)
    )) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOvpLevel(channelAddress, voltage);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageProtectionLevelQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_VOLT, channel_dispatcher::getUProtectionLevel(channelAddress),
        channel_dispatcher::getUSet(channelAddress), channel_dispatcher::getUMax(channelAddress),
        channel_dispatcher::getUMax(channelAddress));
}

scpi_result_t scpi_cmd_sourceVoltageProtectionDelayTime(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    float delay;
    if (!get_duration_param(context, delay, channel_dispatcher::getChannelParams(channelAddress)->OVP_MIN_DELAY, channel_dispatcher::getChannelParams(channelAddress)->OVP_MAX_DELAY, channel_dispatcher::getChannelParams(channelAddress)->OVP_DEFAULT_DELAY)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOvpDelay(channelAddress, delay);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageProtectionDelayTimeQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_delay(context, channel_dispatcher::getOvpDelay(channelAddress));
}

scpi_result_t scpi_cmd_sourceVoltageProtectionState(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    bool state;
    if (!SCPI_ParamBool(context, &state, TRUE)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOvpState(channelAddress, state);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageProtectionStateQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;

    return get_state(context, slotIndex, subchannelIndex, U_STATE);
}

scpi_result_t scpi_cmd_sourceVoltageProtectionTrippedQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_tripped(context, channel_dispatcher::isOvpTripped(channelAddress));
}

static scpi_choice_def_t voltageProtectionType[] = {
    { "HW", VOLTAGE_PROTECTION_TYPE_HW },
    { "SW", VOLTAGE_PROTECTION_TYPE_SW },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

scpi_result_t scpi_cmd_sourceVoltageProtectionType(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (!(channel_dispatcher::getChannelParams(channelAddress)->features & CH_FEATURE_HW_OVP)) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int32_t type;
    if (!SCPI_ParamChoice(context, voltageProtectionType, &type, true)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOvpType(channelAddress, type);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageProtectionTypeQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (!(channel_dispatcher::getChannelParams(channelAddress)->features & CH_FEATURE_HW_OVP)) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, voltageProtectionType, channel_dispatcher::getOvpType(channelAddress));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageSenseSource(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::getPowerChannelIndex(channelAddress) < 2 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED);
        return SCPI_RES_ERR;
    }

    int32_t choice;
    if (!SCPI_ParamChoice(context, internal_external_choice, &choice, TRUE)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::remoteSensingEnable(channelAddress, choice == 0 ? false : true);

    return SCPI_RES_OK;}

scpi_result_t scpi_cmd_sourceVoltageSenseSourceQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::getPowerChannelIndex(channelAddress) < 2 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED);
        return SCPI_RES_ERR;
    }

    SCPI_ResultBool(context, channel_dispatcher::isRemoteSensingEnabled(channelAddress));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageProgramSource(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::getPowerChannelIndex(channelAddress) < 2 && channel_dispatcher::getCouplingType() != channel_dispatcher::COUPLING_TYPE_NONE) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED);
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isTrackingEnabled(channelAddress)) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTE_ERROR_IN_TRACKING_MODE);
        return SCPI_RES_ERR;
    }

    if (!(channel_dispatcher::getChannelParams(channelAddress)->features & CH_FEATURE_RPROG)) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int32_t choice;
    if (!SCPI_ParamChoice(context, internal_external_choice, &choice, TRUE)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::remoteProgrammingEnable(channelAddress, choice == 0 ? false : true);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageProgramSourceQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::getPowerChannelIndex(channelAddress) < 2 && channel_dispatcher::getCouplingType() != channel_dispatcher::COUPLING_TYPE_NONE) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED);
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isTrackingEnabled(channelAddress)) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTE_ERROR_IN_TRACKING_MODE);
        return SCPI_RES_ERR;
    }

    if (!(channel_dispatcher::getChannelParams(channelAddress)->features & CH_FEATURE_RPROG)) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    SCPI_ResultBool(context, channel_dispatcher::isRemoteProgrammingEnabled(channelAddress));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentLimitPositiveImmediateAmplitude(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    float limit;
    if (!get_current_limit_param(context, limit, channelAddress)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setCurrentLimit(channelAddress, limit);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentLimitPositiveImmediateAmplitudeQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_AMPER, channel_dispatcher::getILimit(channelAddress),
                            0, channel_dispatcher::getIMaxLimit(channelAddress),
                            channel_dispatcher::getIMaxLimit(channelAddress));
}

scpi_result_t scpi_cmd_sourceVoltageLimitPositiveImmediateAmplitude(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    //if (channel_dispatcher::isRemoteProgrammingEnabled(channelAddress)) {
    //    SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
    //    return SCPI_RES_ERR;
    //}

    float limit;
    if (!get_voltage_limit_param(context, limit, channelAddress)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setVoltageLimit(channelAddress, limit);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageLimitPositiveImmediateAmplitudeQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_VOLT, channel_dispatcher::getULimit(channelAddress),
                            0, channel_dispatcher::getUMaxLimit(channelAddress),
                            channel_dispatcher::getUMaxLimit(channelAddress));
}

scpi_result_t scpi_cmd_sourcePowerLimit(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isRemoteProgrammingEnabled(channelAddress)) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    float limit;
    if (!get_power_limit_param(context, limit, channelAddress)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setPowerLimit(channelAddress, limit);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePowerLimitQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_WATT,
                            channel_dispatcher::getPowerLimit(channelAddress),
                            channel_dispatcher::getPowerMinLimit(channelAddress),
                            channel_dispatcher::getPowerMaxLimit(channelAddress),
                            channel_dispatcher::getPowerDefaultLimit(channelAddress));
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_sourceCurrentLevelTriggeredAmplitude(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    float current;
    if (!get_current_param(context, current, channelAddress, channel_dispatcher::getIValue(channelAddress))) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setTriggerCurrent(channelAddress, current);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentLevelTriggeredAmplitudeQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(
        context, UNIT_AMPER, channel_dispatcher::getTriggerCurrent(channelAddress),
        channel_dispatcher::getIMin(channelAddress), channel_dispatcher::getIMax(channelAddress),
        channel_dispatcher::getIDef(channelAddress));
}

scpi_result_t scpi_cmd_sourceVoltageLevelTriggeredAmplitude(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    float voltage;
    if (!get_voltage_param(context, voltage, channelAddress, channel_dispatcher::getUValue(channelAddress))) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setTriggerVoltage(channelAddress, voltage);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageLevelTriggeredAmplitudeQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(
        context, UNIT_VOLT, channel_dispatcher::getTriggerVoltage(channelAddress),
        channel_dispatcher::getUMin(channelAddress), channel_dispatcher::getUMax(channelAddress),
        channel_dispatcher::getUDef(channelAddress));
}

scpi_result_t scpi_cmd_sourceListCount(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    scpi_number_t param;
    if (!SCPI_ParamNumber(context, scpi_special_numbers_def, &param, true)) {
        return SCPI_RES_ERR;
    }

    uint16_t count;

    if (param.special) {
        if (param.content.tag == SCPI_NUM_INF) {
            count = 0;
        } else {
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return SCPI_RES_ERR;
        }
    } else {
        if (param.unit != SCPI_UNIT_NONE) {
            SCPI_ErrorPush(context, SCPI_ERROR_INVALID_SUFFIX);
            return SCPI_RES_ERR;
        }

        int value = (int)param.content.value;
        if (value < 0 || value > MAX_LIST_COUNT) {
            SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
            return SCPI_RES_ERR;
        }

        count = value;
    }

    if (!trigger::isIdle()) {
        SCPI_ErrorPush(context, SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setListCount(channelAddress, count);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListCountQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultInt(context, channel_dispatcher::getListCount(channelAddress));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListCurrentLevel(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    float list[MAX_LIST_LENGTH];
    uint16_t listLength = 0;

    uint16_t voltageListLength;
    float *voltageList = channel_dispatcher::getCurrentList(channelAddress, &voltageListLength);

    for (int i = 0;; ++i) {
        scpi_number_t param;
        if (!SCPI_ParamNumber(context, 0, &param, false)) {
            break;
        }

        if (param.unit != SCPI_UNIT_NONE && param.unit != SCPI_UNIT_AMPER) {
            SCPI_ErrorPush(context, SCPI_ERROR_INVALID_SUFFIX);
            return SCPI_RES_ERR;
        }

        float current = (float)param.content.value;

        if (listLength >= MAX_LIST_LENGTH) {
            SCPI_ErrorPush(context, SCPI_ERROR_TOO_MANY_LIST_POINTS);
            return SCPI_RES_ERR;
        }

        if (channel_dispatcher::isCurrentLimitExceeded(channelAddress, current)) {
            SCPI_ErrorPush(context, SCPI_ERROR_CURRENT_LIMIT_EXCEEDED);
            return SCPI_RES_ERR;
        }

        if (voltageListLength > 0) {
            int err;
            if (channel_dispatcher::isPowerLimitExceeded(channelAddress, voltageList[i % voltageListLength], current, &err)) {
                SCPI_ErrorPush(context, err);
                return SCPI_RES_ERR;
            }
        }

        list[listLength++] = current;
    }

    if (listLength == 0) {
        SCPI_ErrorPush(context, SCPI_ERROR_MISSING_PARAMETER);
        return SCPI_RES_ERR;
    }

    if (!trigger::isIdle()) {
        SCPI_ErrorPush(context, SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setCurrentList(channelAddress, list, listLength);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListCurrentLevelQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    uint16_t listLength;
    float *list = channel_dispatcher::getCurrentList(channelAddress, &listLength);
    SCPI_ResultArrayFloat(context, list, listLength, SCPI_FORMAT_ASCII);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListDwell(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    float list[MAX_LIST_LENGTH];
    uint16_t listLength = 0;

    while (true) {
        scpi_number_t param;
        if (!SCPI_ParamNumber(context, 0, &param, false)) {
            break;
        }

        if (param.unit != SCPI_UNIT_NONE && param.unit != SCPI_UNIT_SECOND) {
            SCPI_ErrorPush(context, SCPI_ERROR_INVALID_SUFFIX);
            return SCPI_RES_ERR;
        }

        float dwell = (float)param.content.value;

        if (listLength >= MAX_LIST_LENGTH) {
            SCPI_ErrorPush(context, SCPI_ERROR_TOO_MANY_LIST_POINTS);
            return SCPI_RES_ERR;
        }

        list[listLength++] = dwell;
    }

    if (listLength == 0) {
        SCPI_ErrorPush(context, SCPI_ERROR_MISSING_PARAMETER);
        return SCPI_RES_ERR;
    }

    if (!trigger::isIdle()) {
        SCPI_ErrorPush(context, SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setDwellList(channelAddress, list, listLength);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListDwellQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    uint16_t listLength;
    float *list = channel_dispatcher::getDwellList(channelAddress, &listLength);
    SCPI_ResultArrayFloat(context, list, listLength, SCPI_FORMAT_ASCII);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListVoltageLevel(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    float list[MAX_LIST_LENGTH];
    uint16_t listLength = 0;

    uint16_t currentListLength;
    float *currentList = channel_dispatcher::getCurrentList(channelAddress, &currentListLength);

    for (int i = 0;; ++i) {
        scpi_number_t param;
        if (!SCPI_ParamNumber(context, 0, &param, false)) {
            break;
        }

        if (param.unit != SCPI_UNIT_NONE && param.unit != SCPI_UNIT_VOLT) {
            SCPI_ErrorPush(context, SCPI_ERROR_INVALID_SUFFIX);
            return SCPI_RES_ERR;
        }

        float voltage = (float)param.content.value;

        if (listLength >= MAX_LIST_LENGTH) {
            SCPI_ErrorPush(context, SCPI_ERROR_TOO_MANY_LIST_POINTS);
            return SCPI_RES_ERR;
        }

        if (channel_dispatcher::isVoltageLimitExceeded(channelAddress, voltage)) {
            SCPI_ErrorPush(context, SCPI_ERROR_VOLTAGE_LIMIT_EXCEEDED);
            return SCPI_RES_ERR;
        }

        if (currentListLength > 0) {
            int err;
            if (channel_dispatcher::isPowerLimitExceeded(channelAddress, voltage, currentList[i % currentListLength], &err)) {
                SCPI_ErrorPush(context, err);
                return SCPI_RES_ERR;
            }
        }

        list[listLength++] = voltage;
    }

    if (listLength == 0) {
        SCPI_ErrorPush(context, SCPI_ERROR_MISSING_PARAMETER);
        return SCPI_RES_ERR;
    }

    if (!trigger::isIdle()) {
        SCPI_ErrorPush(context, SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setVoltageList(channelAddress, list, listLength);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListVoltageLevelQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    uint16_t listLength;
    float *list = channel_dispatcher::getVoltageList(channelAddress, &listLength);
    SCPI_ResultArrayFloat(context, list, listLength, SCPI_FORMAT_ASCII);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentRampDuration(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    scpi_number_t param;
    if (!SCPI_ParamNumber(context, scpi_special_numbers_def, &param, true)) {
        return SCPI_RES_ERR;
    }
    float duration;
    if (param.special) {
        if (param.content.tag == SCPI_NUM_MIN) {
            duration = RAMP_DURATION_MIN_VALUE;
        } else if (param.content.tag == SCPI_NUM_MAX) {
            duration = RAMP_DURATION_MAX_VALUE;
        } else if (param.content.tag == SCPI_NUM_DEF) {
            duration = RAMP_DURATION_DEF_VALUE_I;
        } else {
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return SCPI_RES_ERR;
        }
    } else {
        if (param.unit != SCPI_UNIT_NONE && param.unit != SCPI_UNIT_SECOND) {
            SCPI_ErrorPush(context, SCPI_ERROR_INVALID_SUFFIX);
            return SCPI_RES_ERR;
        }

        duration = (float)param.content.value;
    }

    channel_dispatcher::setCurrentRampDuration(channelAddress, duration);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentRampDurationQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_SECOND, channel_dispatcher::getCurrentRampDuration(channelAddress), RAMP_DURATION_MIN_VALUE, RAMP_DURATION_MAX_VALUE, RAMP_DURATION_DEF_VALUE_I);
}

scpi_result_t scpi_cmd_sourceVoltageRampDuration(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    scpi_number_t param;
    if (!SCPI_ParamNumber(context, scpi_special_numbers_def, &param, true)) {
        return SCPI_RES_ERR;
    }
    float duration;
    if (param.special) {
        if (param.content.tag == SCPI_NUM_MIN) {
            duration = channel_dispatcher::getChannelParams(channelAddress)->U_RAMP_DURATION_MIN_VALUE;
        } else if (param.content.tag == SCPI_NUM_MAX) {
            duration = RAMP_DURATION_MAX_VALUE;
        } else if (param.content.tag == SCPI_NUM_DEF) {
            duration = RAMP_DURATION_DEF_VALUE_U;
        } else {
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return SCPI_RES_ERR;
        }
    } else {
        if (param.unit != SCPI_UNIT_NONE && param.unit != SCPI_UNIT_SECOND) {
            SCPI_ErrorPush(context, SCPI_ERROR_INVALID_SUFFIX);
            return SCPI_RES_ERR;
        }

        duration = (float)param.content.value;
    }

    channel_dispatcher::setVoltageRampDuration(channelAddress, duration);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageRampDurationQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_SECOND, channel_dispatcher::getVoltageRampDuration(channelAddress), channel_dispatcher::getChannelParams(channelAddress)->U_RAMP_DURATION_MIN_VALUE, RAMP_DURATION_MAX_VALUE, RAMP_DURATION_DEF_VALUE_U);
}

scpi_result_t scpi_cmd_sourceDigitalDataByte(scpi_t *context) {
	auto channelAddress = getSelectedChannel(context);
    if (!channelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    uint32_t data;
    if (!SCPI_ParamUInt32(context, &data, true)) {
        return SCPI_RES_ERR;
    }

    if (data > 255) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setDigitalOutputData(*channelAddress, data, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalDataByteQ(scpi_t *context) {
	auto channelAddress = getSelectedChannel(context);
    if (!channelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int err;
    uint8_t data;
    if (!channel_dispatcher::getDigitalOutputData(*channelAddress, data, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultUInt8(context, data);

    return SCPI_RES_OK;
}

static scpi_choice_def_t g_sourceModeChoice[] = {
    { "CURRent", SOURCE_MODE_CURRENT },
    { "VOLTage", SOURCE_MODE_VOLTAGE },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

scpi_result_t scpi_cmd_sourceFunctionOn(scpi_t *context) {
    int32_t mode;
    if (!SCPI_ParamChoice(context, g_sourceModeChoice, &mode, true)) {
        return SCPI_RES_ERR;
    }

    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setSourceMode(channelAddress, (SourceMode)mode, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    TriggerMode triggerMode;
    if (channel_dispatcher::getTriggerMode(channelAddress, 0, triggerMode, nullptr)) {
        if (triggerMode == TRIGGER_MODE_FUNCTION_GENERATOR) {
			function_generator::setResourceType(channelAddress, 0,
				mode == SOURCE_MODE_CURRENT ? FUNCTION_GENERATOR_RESOURCE_TYPE_I : FUNCTION_GENERATOR_RESOURCE_TYPE_U, nullptr);
        }
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceFunctionOnQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    SourceMode mode;
    int err;
    if (!channel_dispatcher::getSourceMode(channelAddress, mode, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, g_sourceModeChoice, mode);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentDcRange(scpi_t *context) {
    int32_t range;
    if (!SCPI_ParamInt32(context, &range, true)) {
        return SCPI_RES_ERR;
    }

    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setSourceCurrentRange(channelAddress, range, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentDcRangeQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    uint8_t range;
    int err;
    if (!channel_dispatcher::getSourceCurrentRange(channelAddress, range, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultUInt8(context, range);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageDcRange(scpi_t *context) {
    int32_t range;
    if (!SCPI_ParamInt32(context, &range, true)) {
        return SCPI_RES_ERR;
    }

    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setSourceVoltageRange(channelAddress, range, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageDcRangeQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    uint8_t range;
    int err;
    if (!channel_dispatcher::getSourceVoltageRange(channelAddress, range, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultUInt8(context, range);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePwmState(scpi_t *context) {
    bool enabled;
    if (!SCPI_ParamBool(context, &enabled, true)) {
        return SCPI_RES_ERR;
    }

    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setSourcePwmState(channelAddress, enabled, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePwmStateQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    bool enabled;
    int err;
    if (!channel_dispatcher::getSourcePwmState(channelAddress, enabled, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultBool(context, enabled);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePwmFrequency(scpi_t *context) {
    float frequency;
    if (!SCPI_ParamFloat(context, &frequency, true)) {
        return SCPI_RES_ERR;
    }

    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setSourcePwmFrequency(channelAddress, frequency, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePwmFrequencyQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    float frequency;
    int err;
    if (!channel_dispatcher::getSourcePwmFrequency(channelAddress, frequency, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, frequency);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePwmDuty(scpi_t *context) {
    float duty;
    if (!SCPI_ParamFloat(context, &duty, true)) {
        return SCPI_RES_ERR;
    }

    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setSourcePwmDuty(channelAddress, duty, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePwmDutyQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    float duty;
    int err;
    if (!channel_dispatcher::getSourcePwmDuty(channelAddress, duty, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, duty);

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

static scpi_choice_def_t g_triggerModeChoice[] = {
    { "FIXed", TRIGGER_MODE_FIXED },
    { "LIST", TRIGGER_MODE_LIST },
    { "STEP", TRIGGER_MODE_STEP },
    { "FUNCgen", TRIGGER_MODE_FUNCTION_GENERATOR },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

scpi_result_t scpi_cmd_sourceVoltageMode(scpi_t *context) {
	auto channelAddress = getSelectedChannel(context);
    if (!channelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int32_t triggerMode;
    if (!SCPI_ParamChoice(context, g_triggerModeChoice, &triggerMode, true)) {
        return SCPI_RES_ERR;
    }

    if (!trigger::isIdle()) {
        SCPI_ErrorPush(context, SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
        return SCPI_RES_ERR;
    }

    int resourceIndex;

    if (channel_dispatcher::isPowerChannel(*channelAddress)) {
		resourceIndex = 0;
    } else {
        if (triggerMode != TRIGGER_MODE_FIXED && triggerMode != TRIGGER_MODE_FUNCTION_GENERATOR) {
            SCPI_ErrorPush(context, SCPI_ERROR_PARAMETER_NOT_ALLOWED);
            return SCPI_RES_ERR;
        }

        auto resourceType = channel_dispatcher::getFunctionGeneratorResourceType(*channelAddress, 0);
        if (resourceType == FUNCTION_GENERATOR_RESOURCE_TYPE_U_AND_I) {
            SourceMode mode;
            int err;
            if (!channel_dispatcher::getSourceMode(*channelAddress, mode, &err)) {
                SCPI_ErrorPush(context, err);
                return SCPI_RES_ERR;
            }

            if (mode != SOURCE_MODE_VOLTAGE) {
                SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
                return SCPI_RES_ERR;
            }
        } else if (resourceType != FUNCTION_GENERATOR_RESOURCE_TYPE_U) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }

		resourceIndex = 0;
    }

    int err;
    if (!channel_dispatcher::setTriggerMode(*channelAddress, resourceIndex, (TriggerMode)triggerMode, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageModeQ(scpi_t *context) {
	auto channelAddress = getSelectedChannel(context);
    if (!channelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int resourceIndex;

    if (channel_dispatcher::isPowerChannel(*channelAddress)) {
		resourceIndex = 0;
    } else {
        auto resourceType = channel_dispatcher::getFunctionGeneratorResourceType(*channelAddress, 0);
        if (resourceType == FUNCTION_GENERATOR_RESOURCE_TYPE_U_AND_I) {
            SourceMode mode;
            int err;
            if (!channel_dispatcher::getSourceMode(*channelAddress, mode, &err)) {
                SCPI_ErrorPush(context, err);
                return SCPI_RES_ERR;
            }

            if (mode != SOURCE_MODE_VOLTAGE) {
                SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
                return SCPI_RES_ERR;
            }
        } else if (resourceType != FUNCTION_GENERATOR_RESOURCE_TYPE_U) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }

		resourceIndex = 0;
    }

    TriggerMode triggerMode;
    int err;
	if (!channel_dispatcher::getTriggerMode(*channelAddress, resourceIndex, triggerMode, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, g_triggerModeChoice, triggerMode);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentMode(scpi_t *context) {
	auto channelAddress = getSelectedChannel(context);
    if (!channelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int32_t triggerMode;
    if (!SCPI_ParamChoice(context, g_triggerModeChoice, &triggerMode, true)) {
        return SCPI_RES_ERR;
    }

    if (!trigger::isIdle()) {
        SCPI_ErrorPush(context, SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
        return SCPI_RES_ERR;
    }

	int resourceIndex;

    if (channel_dispatcher::isPowerChannel(*channelAddress)) {
        resourceIndex = 1;
    } else {
        if (triggerMode != TRIGGER_MODE_FIXED && triggerMode != TRIGGER_MODE_FUNCTION_GENERATOR) {
            SCPI_ErrorPush(context, SCPI_ERROR_PARAMETER_NOT_ALLOWED);
            return SCPI_RES_ERR;
        }

        auto resourceType = channel_dispatcher::getFunctionGeneratorResourceType(*channelAddress, 0);
        if (resourceType == FUNCTION_GENERATOR_RESOURCE_TYPE_U_AND_I) {
            SourceMode mode;
            int err;
            if (!channel_dispatcher::getSourceMode(*channelAddress, mode, &err)) {
                SCPI_ErrorPush(context, err);
                return SCPI_RES_ERR;
            }

            if (mode != SOURCE_MODE_CURRENT) {
                SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
                return SCPI_RES_ERR;
            }
        } else if (resourceType != FUNCTION_GENERATOR_RESOURCE_TYPE_I) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }

        resourceIndex = 0;
    }

    int err;
    if (!channel_dispatcher::setTriggerMode(*channelAddress, resourceIndex, (TriggerMode)triggerMode, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentModeQ(scpi_t *context) {
	auto channelAddress = getSelectedChannel(context);
    if (!channelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int resourceIndex;

    if (channel_dispatcher::isPowerChannel(*channelAddress)) {
        resourceIndex = 1;
    } else {
        auto resourceType = channel_dispatcher::getFunctionGeneratorResourceType(*channelAddress, 0);
        if (resourceType == FUNCTION_GENERATOR_RESOURCE_TYPE_U_AND_I) {
            SourceMode mode;
            int err;
            if (!channel_dispatcher::getSourceMode(*channelAddress, mode, &err)) {
                SCPI_ErrorPush(context, err);
                return SCPI_RES_ERR;
            }

            if (mode != SOURCE_MODE_CURRENT) {
                SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
                return SCPI_RES_ERR;
            }
        } else if (resourceType != FUNCTION_GENERATOR_RESOURCE_TYPE_I) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }

		resourceIndex = 0;
    }

    TriggerMode triggerMode;
    int err;
	if (!channel_dispatcher::getTriggerMode(*channelAddress, resourceIndex, triggerMode, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, g_triggerModeChoice, triggerMode);

    return SCPI_RES_OK;
}

static scpi_choice_def_t g_triggerModeDigitalOutputChoice[] = {
    { "FIXed", TRIGGER_MODE_FIXED },
    { "FUNCgen", TRIGGER_MODE_FUNCTION_GENERATOR },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

scpi_result_t scpi_cmd_sourceDigitalMode(scpi_t *context) {
	auto channelAddress = getSelectedChannel(context);
    if (!channelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int32_t pin;
    if (!SCPI_ParamInt(context, &pin, TRUE)) {
        return SCPI_RES_ERR;
    }
	if (pin < 1) {
		SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
		return SCPI_RES_ERR;
	}

	int32_t triggerMode;
	if (!SCPI_ParamChoice(context, g_triggerModeDigitalOutputChoice, &triggerMode, true)) {
		return SCPI_RES_ERR;
	}

	if (!trigger::isIdle()) {
		SCPI_ErrorPush(context, SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
		return SCPI_RES_ERR;
	}

	if (channel_dispatcher::getFunctionGeneratorResourceType(*channelAddress, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}

	int resourceIndex = pin - 1;

	int err;
	if (!channel_dispatcher::setTriggerMode(*channelAddress, resourceIndex, (TriggerMode)triggerMode, &err)) {
		SCPI_ErrorPush(context, err);
		return SCPI_RES_ERR;
	}

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalModeQ(scpi_t *context) {
	auto channelAddress = getSelectedChannel(context);
    if (!channelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int32_t pin;
    if (!SCPI_ParamInt(context, &pin, TRUE)) {
        return SCPI_RES_ERR;
    }
	if (pin < 1) {
		SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
		return SCPI_RES_ERR;
	}

	if (channel_dispatcher::getFunctionGeneratorResourceType(*channelAddress, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    TriggerMode triggerMode;
    int err;
	if (!channel_dispatcher::getTriggerMode(*channelAddress, resourceIndex, triggerMode, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, g_triggerModeDigitalOutputChoice, triggerMode);

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

static scpi_choice_def_t g_waveformChoice[] = {
    { "DC", WAVEFORM_DC },
    { "SINe", WAVEFORM_SINE },
	{ "HALFrectified", WAVEFORM_HALF_RECTIFIED },
	{ "FULLrectified", WAVEFORM_FULL_RECTIFIED },
    { "TRIangle", WAVEFORM_TRIANGLE },
    { "SQUare", WAVEFORM_SQUARE },
    { "PULSe", WAVEFORM_PULSE },
    { "SAWTooth", WAVEFORM_SAWTOOTH },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

static scpi_choice_def_t g_waveformChoiceDigitalOutput[] = {
    { "DC", WAVEFORM_DC },
    { "SQUare", WAVEFORM_SQUARE },
    { "PULSe", WAVEFORM_PULSE },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

scpi_result_t scpi_cmd_sourceVoltageFunctionShape(scpi_t *context) {
	auto channelAddress = getSelectedChannel(context);
    if (!channelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int32_t waveform;
    if (!SCPI_ParamChoice(context, g_waveformChoice, &waveform, true)) {
        return SCPI_RES_ERR;
    }

	int resourceIndex;

    if (channel_dispatcher::isPowerChannel(*channelAddress)) {
        resourceIndex = 0;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(*channelAddress, 0, resourceType, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }

        if (resourceType != FUNCTION_GENERATOR_RESOURCE_TYPE_U) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }
        
        resourceIndex = 0;        
    }

    int err;
    if (!setWaveform(*channelAddress, resourceIndex, (Waveform)waveform, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionShapeQ(scpi_t *context) {
	auto channelAddress = getSelectedChannel(context);
    if (!channelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

	int resourceIndex;

    if (channel_dispatcher::isPowerChannel(*channelAddress)) {
        resourceIndex = 0;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(*channelAddress, 0, resourceType, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }

        if (resourceType != FUNCTION_GENERATOR_RESOURCE_TYPE_U) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }
        
        resourceIndex = 0;        
    }

    Waveform waveform;
    int err;
	if (!getWaveform(*channelAddress, resourceIndex, waveform, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, g_waveformChoice, waveform);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionShape(scpi_t *context) { 
	auto channelAddress = getSelectedChannel(context);
    if (!channelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int32_t waveform;
    if (!SCPI_ParamChoice(context, g_waveformChoice, &waveform, true)) {
        return SCPI_RES_ERR;
    }

	int resourceIndex;

    if (channel_dispatcher::isPowerChannel(*channelAddress)) {
        resourceIndex = 1;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(*channelAddress, 0, resourceType, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }

        if (resourceType != FUNCTION_GENERATOR_RESOURCE_TYPE_I) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }
        
        resourceIndex = 0;        
    }

    int err;
    if (!setWaveform(*channelAddress, resourceIndex, (Waveform)waveform, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionShapeQ(scpi_t *context) {
	auto channelAddress = getSelectedChannel(context);
    if (!channelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

	int resourceIndex;

    if (channel_dispatcher::isPowerChannel(*channelAddress)) {
        resourceIndex = 1;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(*channelAddress, 0, resourceType, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }

        if (resourceType != FUNCTION_GENERATOR_RESOURCE_TYPE_I) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }
        
        resourceIndex = 0;        
    }

    Waveform waveform;
    int err;
	if (!getWaveform(*channelAddress, resourceIndex, waveform, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, g_waveformChoice, waveform);

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t getVoltageFunctionParam(scpi_t *context, ChannelAddress &channelAddress, int &resourceIndex, float &param) {
	auto pChannelAddress = getSelectedChannel(context);
    if (!pChannelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    channelAddress = *pChannelAddress;

	if (!SCPI_ParamFloat(context, &param, true)) {
		return SCPI_RES_ERR;
	}

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        resourceIndex = 0;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(channelAddress, 0, resourceType, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }

        if (resourceType != FUNCTION_GENERATOR_RESOURCE_TYPE_U) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }
        
        resourceIndex = 0;        
    }

	return SCPI_RES_OK;
}

scpi_result_t getVoltageFunctionChannel(scpi_t *context, ChannelAddress &channelAddress, int &resourceIndex) {
	auto pChannelAddress = getSelectedChannel(context);
    if (!pChannelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    channelAddress = *pChannelAddress;

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        resourceIndex = 0;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(channelAddress, 0, resourceType, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }

        if (resourceType != FUNCTION_GENERATOR_RESOURCE_TYPE_U) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }
        
        resourceIndex = 0;        
    }

	return SCPI_RES_OK;
}

scpi_result_t getCurrentFunctionParam(scpi_t *context, ChannelAddress &channelAddress, int &resourceIndex, float &param) {
	auto pChannelAddress = getSelectedChannel(context);
    if (!pChannelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    channelAddress = *pChannelAddress;

	if (!SCPI_ParamFloat(context, &param, true)) {
		return SCPI_RES_ERR;
	}

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        resourceIndex = 1;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(channelAddress, 0, resourceType, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }

        if (resourceType != FUNCTION_GENERATOR_RESOURCE_TYPE_I) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }
        
        resourceIndex = 0;        
    }

	return SCPI_RES_OK;
}

scpi_result_t getCurrentFunctionChannel(scpi_t *context, ChannelAddress &channelAddress, int &resourceIndex) {
	auto pChannelAddress = getSelectedChannel(context);
    if (!pChannelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    channelAddress = *pChannelAddress;

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        resourceIndex = 1;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(channelAddress, 0, resourceType, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }

        if (resourceType != FUNCTION_GENERATOR_RESOURCE_TYPE_I) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }
        
        resourceIndex = 0;        
    }
	
	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionFrequency(scpi_t *context) {
	ChannelAddress channelAddress;
	int resourceIndex;
	float param;
	if (getVoltageFunctionParam(context, channelAddress, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setFrequency(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionFrequencyQ(scpi_t *context) {
	ChannelAddress channelAddress;
    int resourceIndex;
	if (getVoltageFunctionChannel(context, channelAddress, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getFrequency(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionPhaseshift(scpi_t *context) {
	ChannelAddress channelAddress;
	int resourceIndex;
	float param;
	if (getVoltageFunctionParam(context, channelAddress, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setPhaseShift(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionPhaseshiftQ(scpi_t *context) {
	ChannelAddress channelAddress;
    int resourceIndex;
	if (getVoltageFunctionChannel(context, channelAddress, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getPhaseShift(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionAmplitude(scpi_t *context) {
	ChannelAddress channelAddress;
	int resourceIndex;
	float param;
	if (getVoltageFunctionParam(context, channelAddress, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setAmplitude(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionAmplitudeQ(scpi_t *context) {
	ChannelAddress channelAddress;
    int resourceIndex;
	if (getVoltageFunctionChannel(context, channelAddress, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getAmplitude(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionOffset(scpi_t *context) {
	ChannelAddress channelAddress;
	int resourceIndex;
	float param;
	if (getVoltageFunctionParam(context, channelAddress, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setOffset(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionOffsetQ(scpi_t *context) {
	ChannelAddress channelAddress;
    int resourceIndex;
	if (getVoltageFunctionChannel(context, channelAddress, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getOffset(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionDuty(scpi_t *context) {
	ChannelAddress channelAddress;
	int resourceIndex;
	float param;
	if (getVoltageFunctionParam(context, channelAddress, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setDutyCycle(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionDutyQ(scpi_t *context) {
	ChannelAddress channelAddress;
    int resourceIndex;
	if (getVoltageFunctionChannel(context, channelAddress, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getDutyCycle(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionFrequency(scpi_t *context) {
	ChannelAddress channelAddress;
	int resourceIndex;
	float param;
	if (getCurrentFunctionParam(context, channelAddress, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setFrequency(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionFrequencyQ(scpi_t *context) {
	ChannelAddress channelAddress;
    int resourceIndex;
	if (getCurrentFunctionChannel(context, channelAddress, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getFrequency(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionPhaseshift(scpi_t *context) {
	ChannelAddress channelAddress;
	int resourceIndex;
	float param;
	if (getCurrentFunctionParam(context, channelAddress, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setPhaseShift(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionPhaseshiftQ(scpi_t *context) {
	ChannelAddress channelAddress;
    int resourceIndex;
	if (getCurrentFunctionChannel(context, channelAddress, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getPhaseShift(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionAmplitude(scpi_t *context) {
	ChannelAddress channelAddress;
	int resourceIndex;
	float param;
	if (getCurrentFunctionParam(context, channelAddress, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setAmplitude(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionAmplitudeQ(scpi_t *context) {
	ChannelAddress channelAddress;
    int resourceIndex;
	if (getCurrentFunctionChannel(context, channelAddress, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getAmplitude(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionOffset(scpi_t *context) {
	ChannelAddress channelAddress;
	int resourceIndex;
	float param;
	if (getCurrentFunctionParam(context, channelAddress, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setOffset(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionOffsetQ(scpi_t *context) {
	ChannelAddress channelAddress;
    int resourceIndex;
	if (getCurrentFunctionChannel(context, channelAddress, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getOffset(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionDuty(scpi_t *context) {
	ChannelAddress channelAddress;
	int resourceIndex;
	float param;
	if (getCurrentFunctionParam(context, channelAddress, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setDutyCycle(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionDutyQ(scpi_t *context) {
	ChannelAddress channelAddress;
    int resourceIndex;
	if (getCurrentFunctionChannel(context, channelAddress, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getDutyCycle(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t getFunctionParamDigital(scpi_t *context, ChannelAddress &channelAddress, int32_t &pin, float &param) {
    auto pChannelAddress = getSelectedChannel(context);
    if (!pChannelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }
    channelAddress = *pChannelAddress;

    if (!SCPI_ParamInt(context, &pin, TRUE)) {
        return SCPI_RES_ERR;
    }
	if (pin < 1) {
		SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
		return SCPI_RES_ERR;
	}

	if (!SCPI_ParamFloat(context, &param, true)) {
		return SCPI_RES_ERR;
	}

	return SCPI_RES_OK;
}

scpi_result_t getFunctionChannelDigital(scpi_t *context, ChannelAddress &channelAddress, int32_t &pin) {
    auto pChannelAddress = getSelectedChannel(context);
    if (!pChannelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }
    channelAddress = *pChannelAddress;

    if (!SCPI_ParamInt(context, &pin, TRUE)) {
        return SCPI_RES_ERR;
    }
	if (pin < 1) {
		SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
		return SCPI_RES_ERR;
	}

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionShape(scpi_t *context) {
	auto channelAddress = getSelectedChannel(context);
    if (!channelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int32_t pin;
    if (!SCPI_ParamInt(context, &pin, TRUE)) {
        return SCPI_RES_ERR;
    }
	if (pin < 1) {
		SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
		return SCPI_RES_ERR;
	}

    int32_t waveform;
    if (!SCPI_ParamChoice(context, g_waveformChoiceDigitalOutput, &waveform, true)) {
        return SCPI_RES_ERR;
    }

	if (channel_dispatcher::getFunctionGeneratorResourceType(*channelAddress, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}

	int resourceIndex = pin - 1;

    int err;
    if (!setWaveform(*channelAddress, resourceIndex, (Waveform)waveform, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionShapeQ(scpi_t *context) {
	auto channelAddress = getSelectedChannel(context);
    if (!channelAddress) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int32_t pin;
    if (!SCPI_ParamInt(context, &pin, TRUE)) {
        return SCPI_RES_ERR;
    }
	if (pin < 1) {
		SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
		return SCPI_RES_ERR;
	}

	if (channel_dispatcher::getFunctionGeneratorResourceType(*channelAddress, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    Waveform waveform;
    int err;
	if (!getWaveform(*channelAddress, resourceIndex, waveform, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, g_waveformChoiceDigitalOutput, waveform);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionFrequency(scpi_t *context) {
	ChannelAddress channelAddress;
    int32_t pin;
	float param;
	if (getFunctionParamDigital(context, channelAddress, pin, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

	if (channel_dispatcher::getFunctionGeneratorResourceType(channelAddress, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    int err;
    if (!setFrequency(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionFrequencyQ(scpi_t *context) {
	ChannelAddress channelAddress;
    int32_t pin;
	if (getFunctionChannelDigital(context, channelAddress, pin) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

	if (channel_dispatcher::getFunctionGeneratorResourceType(channelAddress, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    float param;
    int err;
	if (!getFrequency(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionPhaseshift(scpi_t *context) {
	ChannelAddress channelAddress;
    int32_t pin;
	float param;
	if (getFunctionParamDigital(context, channelAddress, pin, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

	if (channel_dispatcher::getFunctionGeneratorResourceType(channelAddress, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    int err;
    if (!setPhaseShift(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionPhaseshiftQ(scpi_t *context) {
	ChannelAddress channelAddress;
    int32_t pin;
	if (getFunctionChannelDigital(context, channelAddress, pin) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

	if (channel_dispatcher::getFunctionGeneratorResourceType(channelAddress, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    float param;
    int err;
	if (!getPhaseShift(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionDuty(scpi_t *context) {
	ChannelAddress channelAddress;
    int32_t pin;
	float param;
	if (getFunctionParamDigital(context, channelAddress, pin, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

	if (channel_dispatcher::getFunctionGeneratorResourceType(channelAddress, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    int err;
    if (!setDutyCycle(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionDutyQ(scpi_t *context) {
	ChannelAddress channelAddress;
    int32_t pin;
	if (getFunctionChannelDigital(context, channelAddress, pin) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

	if (channel_dispatcher::getFunctionGeneratorResourceType(channelAddress, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    float param;
    int err;
	if (!getDutyCycle(channelAddress, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

} // namespace scpi
} // namespace psu
} // namespace eez
