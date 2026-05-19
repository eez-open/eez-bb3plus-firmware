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

static scpi_result_t set_step(scpi_t *context, SlotAndSubchannelIndex slotAndSubchannelIndex, bool isVoltage, float min_value, float max_value,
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
        channel_dispatcher::setVoltageStepRaw(slotAndSubchannelIndex, step);
    } else {
        channel_dispatcher::setCurrentStepRaw(slotAndSubchannelIndex, step);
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
        SCPI_ResultBool(context, channel_dispatcher::getOcpState(SlotAndSubchannelIndex{(uint8_t)slotIndex, (uint8_t)subchannelIndex}));
        break;
    case P_STATE:
        SCPI_ResultBool(context, channel_dispatcher::getOppState(SlotAndSubchannelIndex{(uint8_t)slotIndex, (uint8_t)subchannelIndex}));
        break;
    default:
        SCPI_ResultBool(context, channel_dispatcher::getOvpState(SlotAndSubchannelIndex{(uint8_t)slotIndex, (uint8_t)subchannelIndex}));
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
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        if (!checkPowerChannel(context, channel_dispatcher::getChannelIndex(slotAndSubchannelIndex))) {
            return SCPI_RES_ERR;
        }
    }

    float current;
    if (!get_current_param(context, current, slotAndSubchannelIndex, channel_dispatcher::isPowerChannel(slotAndSubchannelIndex) ? channel_dispatcher::getIValue(slotAndSubchannelIndex) : nullptr)) {
        return SCPI_RES_ERR;
    }


    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        if (channel_dispatcher::getCurrentTriggerMode(slotAndSubchannelIndex) != TRIGGER_MODE_FIXED && !trigger::isIdle()) {
            SCPI_ErrorPush(context, SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
            return SCPI_RES_ERR;
        }

        if (channel_dispatcher::isCurrentLimitExceeded(slotAndSubchannelIndex, current)) {
            SCPI_ErrorPush(context, SCPI_ERROR_CURRENT_LIMIT_EXCEEDED);
            return SCPI_RES_ERR;
        }

        int err;
        if (channel_dispatcher::isPowerLimitExceeded(slotAndSubchannelIndex, channel_dispatcher::getUSet(slotAndSubchannelIndex), current, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }

        channel_dispatcher::setCurrent(slotAndSubchannelIndex, current);
    } else {
        int err;
        if (!channel_dispatcher::setCurrent(slotAndSubchannelIndex, current, &err)) {
            SCPI_ErrorPush(context, err);
        }
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentLevelImmediateAmplitudeQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        if (!checkPowerChannel(context, channel_dispatcher::getChannelIndex(slotAndSubchannelIndex))) {
            return SCPI_RES_ERR;
        }
    }

    delay(10000);

    float value;

    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        value = channel_dispatcher::getISet(slotAndSubchannelIndex);
    } else {
        int err;
        if (!channel_dispatcher::getCurrent(slotAndSubchannelIndex, value, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }        
    }

    return get_source_value(context, UNIT_AMPER, value,
        channel_dispatcher::getIMin(slotAndSubchannelIndex),
        channel_dispatcher::getIMax(slotAndSubchannelIndex),
        channel_dispatcher::getIDef(slotAndSubchannelIndex));
}

scpi_result_t scpi_cmd_sourceVoltageLevelImmediateAmplitude(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        if (!checkPowerChannel(context, channel_dispatcher::getChannelIndex(slotAndSubchannelIndex))) {
            return SCPI_RES_ERR;
        }
    }

    float voltage;
    if (!get_voltage_param(context, voltage, slotAndSubchannelIndex, channel_dispatcher::isPowerChannel(slotAndSubchannelIndex) ? channel_dispatcher::getUValue(slotAndSubchannelIndex) : nullptr)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        if (channel_dispatcher::getVoltageTriggerMode(slotAndSubchannelIndex) != TRIGGER_MODE_FIXED && !trigger::isIdle()) {
            SCPI_ErrorPush(context, SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
            return SCPI_RES_ERR;
        }

        if (channel_dispatcher::isRemoteProgrammingEnabled(slotAndSubchannelIndex)) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }

        if (channel_dispatcher::isVoltageLimitExceeded(slotAndSubchannelIndex, voltage)) {
            SCPI_ErrorPush(context, SCPI_ERROR_VOLTAGE_LIMIT_EXCEEDED);
            return SCPI_RES_ERR;
        }

        int err;
        if (channel_dispatcher::isPowerLimitExceeded(slotAndSubchannelIndex, voltage, channel_dispatcher::getISet(slotAndSubchannelIndex), &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }

        channel_dispatcher::setVoltage(slotAndSubchannelIndex, voltage);
    } else {
        int err;
        if (!channel_dispatcher::setVoltage(slotAndSubchannelIndex, voltage, &err)) {
            SCPI_ErrorPush(context, err);
        }
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageLevelImmediateAmplitudeQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        if (!checkPowerChannel(context, channel_dispatcher::getChannelIndex(slotAndSubchannelIndex))) {
            return SCPI_RES_ERR;
        }
    }

    float value;

    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        if (channel_dispatcher::isRemoteProgrammingEnabled(slotAndSubchannelIndex)) {
            value = channel_dispatcher::getUMonDac(slotAndSubchannelIndex);
        } else {
            value = channel_dispatcher::getUSet(slotAndSubchannelIndex);
        }
    } else {
        int err;
        if (!channel_dispatcher::getVoltage(slotAndSubchannelIndex, value, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }        
    }

    return get_source_value(context, UNIT_VOLT, value,
        channel_dispatcher::getUMin(slotAndSubchannelIndex),
        channel_dispatcher::getUMax(slotAndSubchannelIndex),
        channel_dispatcher::getUDef(slotAndSubchannelIndex));
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_sourceCurrentLevelImmediateStepIncrement(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return set_step(context, slotAndSubchannelIndex, false, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->I_MIN_STEP, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->I_MAX_STEP, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->I_DEF_STEP, SCPI_UNIT_AMPER);
}

scpi_result_t scpi_cmd_sourceCurrentLevelImmediateStepIncrementQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_AMPER, channel_dispatcher::getCurrentStep(slotAndSubchannelIndex), channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->I_DEF_STEP);
}

scpi_result_t scpi_cmd_sourceVoltageLevelImmediateStepIncrement(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return set_step(context, slotAndSubchannelIndex, true, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->U_MIN_STEP, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->U_MAX_STEP, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->U_DEF_STEP, SCPI_UNIT_VOLT);
}

scpi_result_t scpi_cmd_sourceVoltageLevelImmediateStepIncrementQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_VOLT, channel_dispatcher::getVoltageStep(slotAndSubchannelIndex), channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->U_DEF_STEP);
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_sourceCurrentProtectionDelayTime(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    float delay;
    if (!get_duration_param(context, delay, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->OCP_MIN_DELAY, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->OCP_MAX_DELAY, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->OCP_DEFAULT_DELAY)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOcpDelay(slotAndSubchannelIndex, delay);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentProtectionDelayTimeQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_delay(context, channel_dispatcher::getOcpDelay(slotAndSubchannelIndex));
}

scpi_result_t scpi_cmd_sourceCurrentProtectionState(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    bool state;
    if (!SCPI_ParamBool(context, &state, TRUE)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOcpState(slotAndSubchannelIndex, state);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentProtectionStateQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;

    return get_state(context, slotIndex, subchannelIndex, I_STATE);
}

scpi_result_t scpi_cmd_sourceCurrentProtectionTrippedQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_tripped(context, channel_dispatcher::isOcpTripped(slotAndSubchannelIndex));
}

scpi_result_t scpi_cmd_sourcePowerProtectionLevel(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    float power;
    if (!get_power_param(context, power, channel_dispatcher::getOppMinLevel(slotAndSubchannelIndex),
                         channel_dispatcher::getOppMaxLevel(slotAndSubchannelIndex),
                         channel_dispatcher::getOppDefaultLevel(slotAndSubchannelIndex))) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOppLevel(slotAndSubchannelIndex, power);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePowerProtectionLevelQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_WATT, channel_dispatcher::getPowerProtectionLevel(slotAndSubchannelIndex),
        channel_dispatcher::getOppMinLevel(slotAndSubchannelIndex),
        channel_dispatcher::getOppMaxLevel(slotAndSubchannelIndex),
        channel_dispatcher::getOppDefaultLevel(slotAndSubchannelIndex)
    );
}

scpi_result_t scpi_cmd_sourcePowerProtectionDelayTime(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    float delay;
    if (!get_duration_param(context, delay, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->OPP_MIN_DELAY, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->OPP_MAX_DELAY, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->OPP_DEFAULT_DELAY)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOppDelay(slotAndSubchannelIndex, delay);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePowerProtectionDelayTimeQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_delay(context, channel_dispatcher::getOppDelay(slotAndSubchannelIndex));
}

scpi_result_t scpi_cmd_sourcePowerProtectionState(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    bool state;
    if (!SCPI_ParamBool(context, &state, TRUE)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOppState(slotAndSubchannelIndex, state);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePowerProtectionStateQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;

    return get_state(context, slotIndex, subchannelIndex, P_STATE);
}

scpi_result_t scpi_cmd_sourcePowerProtectionTrippedQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_tripped(context, channel_dispatcher::isOppTripped(slotAndSubchannelIndex));
}

scpi_result_t scpi_cmd_sourceVoltageProtectionLevel(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    float voltage;
    if (!get_voltage_protection_level_param(
        context, 
        voltage, 
        channel_dispatcher::getUSet(slotAndSubchannelIndex),
        channel_dispatcher::getUMax(slotAndSubchannelIndex),
        channel_dispatcher::getUMaxOvpLevel(slotAndSubchannelIndex)
    )) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOvpLevel(slotAndSubchannelIndex, voltage);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageProtectionLevelQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_VOLT, channel_dispatcher::getUProtectionLevel(slotAndSubchannelIndex),
        channel_dispatcher::getUSet(slotAndSubchannelIndex), channel_dispatcher::getUMax(slotAndSubchannelIndex),
        channel_dispatcher::getUMax(slotAndSubchannelIndex));
}

scpi_result_t scpi_cmd_sourceVoltageProtectionDelayTime(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    float delay;
    if (!get_duration_param(context, delay, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->OVP_MIN_DELAY, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->OVP_MAX_DELAY, channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->OVP_DEFAULT_DELAY)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOvpDelay(slotAndSubchannelIndex, delay);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageProtectionDelayTimeQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_delay(context, channel_dispatcher::getOvpDelay(slotAndSubchannelIndex));
}

scpi_result_t scpi_cmd_sourceVoltageProtectionState(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    bool state;
    if (!SCPI_ParamBool(context, &state, TRUE)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOvpState(slotAndSubchannelIndex, state);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageProtectionStateQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;

    return get_state(context, slotIndex, subchannelIndex, U_STATE);
}

scpi_result_t scpi_cmd_sourceVoltageProtectionTrippedQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_tripped(context, channel_dispatcher::isOvpTripped(slotAndSubchannelIndex));
}

static scpi_choice_def_t voltageProtectionType[] = {
    { "HW", VOLTAGE_PROTECTION_TYPE_HW },
    { "SW", VOLTAGE_PROTECTION_TYPE_SW },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

scpi_result_t scpi_cmd_sourceVoltageProtectionType(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    if (!(channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->features & CH_FEATURE_HW_OVP)) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int32_t type;
    if (!SCPI_ParamChoice(context, voltageProtectionType, &type, true)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOvpType(slotAndSubchannelIndex, type);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageProtectionTypeQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    if (!(channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->features & CH_FEATURE_HW_OVP)) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, voltageProtectionType, channel_dispatcher::getOvpType(slotAndSubchannelIndex));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageSenseSource(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::getChannelIndex(slotAndSubchannelIndex) < 2 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED);
        return SCPI_RES_ERR;
    }

    int32_t choice;
    if (!SCPI_ParamChoice(context, internal_external_choice, &choice, TRUE)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::remoteSensingEnable(slotAndSubchannelIndex, choice == 0 ? false : true);

    return SCPI_RES_OK;}

scpi_result_t scpi_cmd_sourceVoltageSenseSourceQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::getChannelIndex(slotAndSubchannelIndex) < 2 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED);
        return SCPI_RES_ERR;
    }

    SCPI_ResultBool(context, channel_dispatcher::isRemoteSensingEnabled(slotAndSubchannelIndex));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageProgramSource(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::getChannelIndex(slotAndSubchannelIndex) < 2 && channel_dispatcher::getCouplingType() != channel_dispatcher::COUPLING_TYPE_NONE) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED);
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isTrackingEnabled(slotAndSubchannelIndex)) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTE_ERROR_IN_TRACKING_MODE);
        return SCPI_RES_ERR;
    }

    if (!(channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->features & CH_FEATURE_RPROG)) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int32_t choice;
    if (!SCPI_ParamChoice(context, internal_external_choice, &choice, TRUE)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::remoteProgrammingEnable(slotAndSubchannelIndex, choice == 0 ? false : true);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageProgramSourceQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::getChannelIndex(slotAndSubchannelIndex) < 2 && channel_dispatcher::getCouplingType() != channel_dispatcher::COUPLING_TYPE_NONE) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED);
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isTrackingEnabled(slotAndSubchannelIndex)) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTE_ERROR_IN_TRACKING_MODE);
        return SCPI_RES_ERR;
    }

    if (!(channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->features & CH_FEATURE_RPROG)) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    SCPI_ResultBool(context, channel_dispatcher::isRemoteProgrammingEnabled(slotAndSubchannelIndex));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentLimitPositiveImmediateAmplitude(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    float limit;
    if (!get_current_limit_param(context, limit, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setCurrentLimit(slotAndSubchannelIndex, limit);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentLimitPositiveImmediateAmplitudeQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_AMPER, channel_dispatcher::getILimit(slotAndSubchannelIndex),
                            0, channel_dispatcher::getIMaxLimit(slotAndSubchannelIndex),
                            channel_dispatcher::getIMaxLimit(slotAndSubchannelIndex));
}

scpi_result_t scpi_cmd_sourceVoltageLimitPositiveImmediateAmplitude(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    //if (channel_dispatcher::isRemoteProgrammingEnabled(slotAndSubchannelIndex)) {
    //    SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
    //    return SCPI_RES_ERR;
    //}

    float limit;
    if (!get_voltage_limit_param(context, limit, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setVoltageLimit(slotAndSubchannelIndex, limit);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageLimitPositiveImmediateAmplitudeQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_VOLT, channel_dispatcher::getULimit(slotAndSubchannelIndex),
                            0, channel_dispatcher::getUMaxLimit(slotAndSubchannelIndex),
                            channel_dispatcher::getUMaxLimit(slotAndSubchannelIndex));
}

scpi_result_t scpi_cmd_sourcePowerLimit(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isRemoteProgrammingEnabled(slotAndSubchannelIndex)) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    float limit;
    if (!get_power_limit_param(context, limit, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setPowerLimit(slotAndSubchannelIndex, limit);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePowerLimitQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_WATT,
                            channel_dispatcher::getPowerLimit(slotAndSubchannelIndex),
                            channel_dispatcher::getPowerMinLimit(slotAndSubchannelIndex),
                            channel_dispatcher::getPowerMaxLimit(slotAndSubchannelIndex),
                            channel_dispatcher::getPowerDefaultLimit(slotAndSubchannelIndex));
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_sourceCurrentLevelTriggeredAmplitude(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    float current;
    if (!get_current_param(context, current, slotAndSubchannelIndex, channel_dispatcher::getIValue(slotAndSubchannelIndex))) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setTriggerCurrent(slotAndSubchannelIndex, current);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentLevelTriggeredAmplitudeQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(
        context, UNIT_AMPER, channel_dispatcher::getTriggerCurrent(slotAndSubchannelIndex),
        channel_dispatcher::getIMin(slotAndSubchannelIndex), channel_dispatcher::getIMax(slotAndSubchannelIndex),
        channel_dispatcher::getIDef(slotAndSubchannelIndex));
}

scpi_result_t scpi_cmd_sourceVoltageLevelTriggeredAmplitude(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    float voltage;
    if (!get_voltage_param(context, voltage, slotAndSubchannelIndex, channel_dispatcher::getUValue(slotAndSubchannelIndex))) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setTriggerVoltage(slotAndSubchannelIndex, voltage);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageLevelTriggeredAmplitudeQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(
        context, UNIT_VOLT, channel_dispatcher::getTriggerVoltage(slotAndSubchannelIndex),
        channel_dispatcher::getUMin(slotAndSubchannelIndex), channel_dispatcher::getUMax(slotAndSubchannelIndex),
        channel_dispatcher::getUDef(slotAndSubchannelIndex));
}

scpi_result_t scpi_cmd_sourceListCount(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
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

    channel_dispatcher::setListCount(slotAndSubchannelIndex, count);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListCountQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultInt(context, channel_dispatcher::getListCount(slotAndSubchannelIndex));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListCurrentLevel(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    float list[MAX_LIST_LENGTH];
    uint16_t listLength = 0;

    uint16_t voltageListLength;
    float *voltageList = channel_dispatcher::getCurrentList(slotAndSubchannelIndex, &voltageListLength);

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

        if (channel_dispatcher::isCurrentLimitExceeded(slotAndSubchannelIndex, current)) {
            SCPI_ErrorPush(context, SCPI_ERROR_CURRENT_LIMIT_EXCEEDED);
            return SCPI_RES_ERR;
        }

        if (voltageListLength > 0) {
            int err;
            if (channel_dispatcher::isPowerLimitExceeded(slotAndSubchannelIndex, voltageList[i % voltageListLength], current, &err)) {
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

    channel_dispatcher::setCurrentList(slotAndSubchannelIndex, list, listLength);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListCurrentLevelQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    uint16_t listLength;
    float *list = channel_dispatcher::getCurrentList(slotAndSubchannelIndex, &listLength);
    SCPI_ResultArrayFloat(context, list, listLength, SCPI_FORMAT_ASCII);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListDwell(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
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

    channel_dispatcher::setDwellList(slotAndSubchannelIndex, list, listLength);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListDwellQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    uint16_t listLength;
    float *list = channel_dispatcher::getDwellList(slotAndSubchannelIndex, &listLength);
    SCPI_ResultArrayFloat(context, list, listLength, SCPI_FORMAT_ASCII);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListVoltageLevel(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    float list[MAX_LIST_LENGTH];
    uint16_t listLength = 0;

    uint16_t currentListLength;
    float *currentList = channel_dispatcher::getCurrentList(slotAndSubchannelIndex, &currentListLength);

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

        if (channel_dispatcher::isVoltageLimitExceeded(slotAndSubchannelIndex, voltage)) {
            SCPI_ErrorPush(context, SCPI_ERROR_VOLTAGE_LIMIT_EXCEEDED);
            return SCPI_RES_ERR;
        }

        if (currentListLength > 0) {
            int err;
            if (channel_dispatcher::isPowerLimitExceeded(slotAndSubchannelIndex, voltage, currentList[i % currentListLength], &err)) {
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

    channel_dispatcher::setVoltageList(slotAndSubchannelIndex, list, listLength);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListVoltageLevelQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    uint16_t listLength;
    float *list = channel_dispatcher::getVoltageList(slotAndSubchannelIndex, &listLength);
    SCPI_ResultArrayFloat(context, list, listLength, SCPI_FORMAT_ASCII);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentRampDuration(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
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

    channel_dispatcher::setCurrentRampDuration(slotAndSubchannelIndex, duration);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentRampDurationQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_SECOND, channel_dispatcher::getCurrentRampDuration(slotAndSubchannelIndex), RAMP_DURATION_MIN_VALUE, RAMP_DURATION_MAX_VALUE, RAMP_DURATION_DEF_VALUE_I);
}

scpi_result_t scpi_cmd_sourceVoltageRampDuration(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    scpi_number_t param;
    if (!SCPI_ParamNumber(context, scpi_special_numbers_def, &param, true)) {
        return SCPI_RES_ERR;
    }
    float duration;
    if (param.special) {
        if (param.content.tag == SCPI_NUM_MIN) {
            duration = channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->U_RAMP_DURATION_MIN_VALUE;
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

    channel_dispatcher::setVoltageRampDuration(slotAndSubchannelIndex, duration);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageRampDurationQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromCommandNumber(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_SECOND, channel_dispatcher::getVoltageRampDuration(slotAndSubchannelIndex), channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->U_RAMP_DURATION_MIN_VALUE, RAMP_DURATION_MAX_VALUE, RAMP_DURATION_DEF_VALUE_U);
}

scpi_result_t scpi_cmd_sourceDigitalDataByte(scpi_t *context) {
	auto slotAndSubchannelIndex = getSelectedChannel(context);
    if (!slotAndSubchannelIndex) {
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
    if (!channel_dispatcher::setDigitalOutputData(*slotAndSubchannelIndex, data, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalDataByteQ(scpi_t *context) {
	auto slotAndSubchannelIndex = getSelectedChannel(context);
    if (!slotAndSubchannelIndex) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int err;
    uint8_t data;
    if (!channel_dispatcher::getDigitalOutputData(*slotAndSubchannelIndex, data, &err)) {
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

    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setSourceMode(slotAndSubchannelIndex, (SourceMode)mode, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    TriggerMode triggerMode;
    if (channel_dispatcher::getTriggerMode(slotAndSubchannelIndex, 0, triggerMode, nullptr)) {
        if (triggerMode == TRIGGER_MODE_FUNCTION_GENERATOR) {
			function_generator::setResourceType(slotAndSubchannelIndex, 0,
				mode == SOURCE_MODE_CURRENT ? FUNCTION_GENERATOR_RESOURCE_TYPE_I : FUNCTION_GENERATOR_RESOURCE_TYPE_U, nullptr);
        }
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceFunctionOnQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    SourceMode mode;
    int err;
    if (!channel_dispatcher::getSourceMode(slotAndSubchannelIndex, mode, &err)) {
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

    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setSourceCurrentRange(slotAndSubchannelIndex, range, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentDcRangeQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    uint8_t range;
    int err;
    if (!channel_dispatcher::getSourceCurrentRange(slotAndSubchannelIndex, range, &err)) {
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

    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setSourceVoltageRange(slotAndSubchannelIndex, range, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageDcRangeQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    uint8_t range;
    int err;
    if (!channel_dispatcher::getSourceVoltageRange(slotAndSubchannelIndex, range, &err)) {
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

    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setSourcePwmState(slotAndSubchannelIndex, enabled, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePwmStateQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    bool enabled;
    int err;
    if (!channel_dispatcher::getSourcePwmState(slotAndSubchannelIndex, enabled, &err)) {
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

    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setSourcePwmFrequency(slotAndSubchannelIndex, frequency, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePwmFrequencyQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    float frequency;
    int err;
    if (!channel_dispatcher::getSourcePwmFrequency(slotAndSubchannelIndex, frequency, &err)) {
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

    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setSourcePwmDuty(slotAndSubchannelIndex, duty, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourcePwmDutyQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    float duty;
    int err;
    if (!channel_dispatcher::getSourcePwmDuty(slotAndSubchannelIndex, duty, &err)) {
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
	auto slotAndSubchannelIndex = getSelectedChannel(context);
    if (!slotAndSubchannelIndex) {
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

    if (channel_dispatcher::isPowerChannel(*slotAndSubchannelIndex)) {
		resourceIndex = 0;
    } else {
        if (triggerMode != TRIGGER_MODE_FIXED && triggerMode != TRIGGER_MODE_FUNCTION_GENERATOR) {
            SCPI_ErrorPush(context, SCPI_ERROR_PARAMETER_NOT_ALLOWED);
            return SCPI_RES_ERR;
        }

        auto resourceType = g_slots[slotAndSubchannelIndex->slotIndex]->getFunctionGeneratorResourceType(slotAndSubchannelIndex->subchannelIndex, 0);
        if (resourceType == FUNCTION_GENERATOR_RESOURCE_TYPE_U_AND_I) {
            SourceMode mode;
            int err;
            if (!channel_dispatcher::getSourceMode(*slotAndSubchannelIndex, mode, &err)) {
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
    if (!channel_dispatcher::setTriggerMode(*slotAndSubchannelIndex, resourceIndex, (TriggerMode)triggerMode, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageModeQ(scpi_t *context) {
	auto slotAndSubchannelIndex = getSelectedChannel(context);
    if (!slotAndSubchannelIndex) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int resourceIndex;

    if (channel_dispatcher::isPowerChannel(*slotAndSubchannelIndex)) {
		resourceIndex = 0;
    } else {
        auto resourceType = g_slots[slotAndSubchannelIndex->slotIndex]->getFunctionGeneratorResourceType(slotAndSubchannelIndex->subchannelIndex, 0);
        if (resourceType == FUNCTION_GENERATOR_RESOURCE_TYPE_U_AND_I) {
            SourceMode mode;
            int err;
            if (!channel_dispatcher::getSourceMode(*slotAndSubchannelIndex, mode, &err)) {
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
	if (!channel_dispatcher::getTriggerMode(*slotAndSubchannelIndex, resourceIndex, triggerMode, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, g_triggerModeChoice, triggerMode);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentMode(scpi_t *context) {
	auto slotAndSubchannelIndex = getSelectedChannel(context);
    if (!slotAndSubchannelIndex) {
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

    if (channel_dispatcher::isPowerChannel(*slotAndSubchannelIndex)) {
        resourceIndex = 1;
    } else {
        if (triggerMode != TRIGGER_MODE_FIXED && triggerMode != TRIGGER_MODE_FUNCTION_GENERATOR) {
            SCPI_ErrorPush(context, SCPI_ERROR_PARAMETER_NOT_ALLOWED);
            return SCPI_RES_ERR;
        }

        auto resourceType = g_slots[slotAndSubchannelIndex->slotIndex]->getFunctionGeneratorResourceType(slotAndSubchannelIndex->subchannelIndex, 0);
        if (resourceType == FUNCTION_GENERATOR_RESOURCE_TYPE_U_AND_I) {
            SourceMode mode;
            int err;
            if (!channel_dispatcher::getSourceMode(*slotAndSubchannelIndex, mode, &err)) {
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
    if (!channel_dispatcher::setTriggerMode(*slotAndSubchannelIndex, resourceIndex, (TriggerMode)triggerMode, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentModeQ(scpi_t *context) {
	auto slotAndSubchannelIndex = getSelectedChannel(context);
    if (!slotAndSubchannelIndex) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int resourceIndex;

    if (channel_dispatcher::isPowerChannel(*slotAndSubchannelIndex)) {
        resourceIndex = 1;
    } else {
        auto resourceType = g_slots[slotAndSubchannelIndex->slotIndex]->getFunctionGeneratorResourceType(slotAndSubchannelIndex->subchannelIndex, 0);
        if (resourceType == FUNCTION_GENERATOR_RESOURCE_TYPE_U_AND_I) {
            SourceMode mode;
            int err;
            if (!channel_dispatcher::getSourceMode(*slotAndSubchannelIndex, mode, &err)) {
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
	if (!g_slots[slotAndSubchannelIndex->slotIndex]->getFunctionGeneratorResourceTriggerMode(slotAndSubchannelIndex->subchannelIndex, resourceIndex, triggerMode, &err)) {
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
	auto slotAndSubchannelIndex = getSelectedChannel(context);
    if (!slotAndSubchannelIndex) {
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

	if (g_slots[slotAndSubchannelIndex->slotIndex]->getFunctionGeneratorResourceType(slotAndSubchannelIndex->subchannelIndex, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}

	int resourceIndex = pin - 1;

	int err;
	if (!channel_dispatcher::setTriggerMode(*slotAndSubchannelIndex, resourceIndex, (TriggerMode)triggerMode, &err)) {
		SCPI_ErrorPush(context, err);
		return SCPI_RES_ERR;
	}

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalModeQ(scpi_t *context) {
	auto slotAndSubchannelIndex = getSelectedChannel(context);
    if (!slotAndSubchannelIndex) {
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

	if (g_slots[slotAndSubchannelIndex->slotIndex]->getFunctionGeneratorResourceType(slotAndSubchannelIndex->subchannelIndex, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    TriggerMode triggerMode;
    int err;
	if (!g_slots[slotAndSubchannelIndex->slotIndex]->getFunctionGeneratorResourceTriggerMode(slotAndSubchannelIndex->subchannelIndex, resourceIndex, triggerMode, &err)) {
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
	auto slotAndSubchannelIndex = getSelectedChannel(context);
    if (!slotAndSubchannelIndex) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int32_t waveform;
    if (!SCPI_ParamChoice(context, g_waveformChoice, &waveform, true)) {
        return SCPI_RES_ERR;
    }

	int resourceIndex;

    if (channel_dispatcher::isPowerChannel(*slotAndSubchannelIndex)) {
        resourceIndex = 0;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(*slotAndSubchannelIndex, 0, resourceType, &err)) {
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
    if (!setWaveform(*slotAndSubchannelIndex, resourceIndex, (Waveform)waveform, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionShapeQ(scpi_t *context) {
	auto slotAndSubchannelIndex = getSelectedChannel(context);
    if (!slotAndSubchannelIndex) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

	int resourceIndex;

    if (channel_dispatcher::isPowerChannel(*slotAndSubchannelIndex)) {
        resourceIndex = 0;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(*slotAndSubchannelIndex, 0, resourceType, &err)) {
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
	if (!getWaveform(*slotAndSubchannelIndex, resourceIndex, waveform, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, g_waveformChoice, waveform);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionShape(scpi_t *context) { 
	auto slotAndSubchannelIndex = getSelectedChannel(context);
    if (!slotAndSubchannelIndex) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    int32_t waveform;
    if (!SCPI_ParamChoice(context, g_waveformChoice, &waveform, true)) {
        return SCPI_RES_ERR;
    }

	int resourceIndex;

    if (channel_dispatcher::isPowerChannel(*slotAndSubchannelIndex)) {
        resourceIndex = 1;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(*slotAndSubchannelIndex, 0, resourceType, &err)) {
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
    if (!setWaveform(*slotAndSubchannelIndex, resourceIndex, (Waveform)waveform, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionShapeQ(scpi_t *context) {
	auto slotAndSubchannelIndex = getSelectedChannel(context);
    if (!slotAndSubchannelIndex) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

	int resourceIndex;

    if (channel_dispatcher::isPowerChannel(*slotAndSubchannelIndex)) {
        resourceIndex = 1;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(*slotAndSubchannelIndex, 0, resourceType, &err)) {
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
	if (!getWaveform(*slotAndSubchannelIndex, resourceIndex, waveform, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, g_waveformChoice, waveform);

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t getVoltageFunctionParam(scpi_t *context, SlotAndSubchannelIndex &slotAndSubchannelIndex, int &resourceIndex, float &param) {
	auto pSlotAndSubchannelIndex = getSelectedChannel(context);
    if (!pSlotAndSubchannelIndex) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    slotAndSubchannelIndex = *pSlotAndSubchannelIndex;

	if (!SCPI_ParamFloat(context, &param, true)) {
		return SCPI_RES_ERR;
	}

    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        resourceIndex = 0;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(slotAndSubchannelIndex, 0, resourceType, &err)) {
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

scpi_result_t getVoltageFunctionChannel(scpi_t *context, SlotAndSubchannelIndex &slotAndSubchannelIndex, int &resourceIndex) {
	auto pSlotAndSubchannelIndex = getSelectedChannel(context);
    if (!pSlotAndSubchannelIndex) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    slotAndSubchannelIndex = *pSlotAndSubchannelIndex;

    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        resourceIndex = 0;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(slotAndSubchannelIndex, 0, resourceType, &err)) {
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

scpi_result_t getCurrentFunctionParam(scpi_t *context, SlotAndSubchannelIndex &slotAndSubchannelIndex, int &resourceIndex, float &param) {
	auto pSlotAndSubchannelIndex = getSelectedChannel(context);
    if (!pSlotAndSubchannelIndex) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    slotAndSubchannelIndex = *pSlotAndSubchannelIndex;

	if (!SCPI_ParamFloat(context, &param, true)) {
		return SCPI_RES_ERR;
	}

    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        resourceIndex = 1;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(slotAndSubchannelIndex, 0, resourceType, &err)) {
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

scpi_result_t getCurrentFunctionChannel(scpi_t *context, SlotAndSubchannelIndex &slotAndSubchannelIndex, int &resourceIndex) {
	auto pSlotAndSubchannelIndex = getSelectedChannel(context);
    if (!pSlotAndSubchannelIndex) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    slotAndSubchannelIndex = *pSlotAndSubchannelIndex;

    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        resourceIndex = 1;
    } else {
        FunctionGeneratorResourceType resourceType;
        int err;
        if (!getResourceType(slotAndSubchannelIndex, 0, resourceType, &err)) {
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
	SlotAndSubchannelIndex slotAndSubchannelIndex;
	int resourceIndex;
	float param;
	if (getVoltageFunctionParam(context, slotAndSubchannelIndex, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setFrequency(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionFrequencyQ(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int resourceIndex;
	if (getVoltageFunctionChannel(context, slotAndSubchannelIndex, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getFrequency(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionPhaseshift(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
	int resourceIndex;
	float param;
	if (getVoltageFunctionParam(context, slotAndSubchannelIndex, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setPhaseShift(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionPhaseshiftQ(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int resourceIndex;
	if (getVoltageFunctionChannel(context, slotAndSubchannelIndex, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getPhaseShift(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionAmplitude(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
	int resourceIndex;
	float param;
	if (getVoltageFunctionParam(context, slotAndSubchannelIndex, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setAmplitude(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionAmplitudeQ(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int resourceIndex;
	if (getVoltageFunctionChannel(context, slotAndSubchannelIndex, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getAmplitude(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionOffset(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
	int resourceIndex;
	float param;
	if (getVoltageFunctionParam(context, slotAndSubchannelIndex, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setOffset(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionOffsetQ(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int resourceIndex;
	if (getVoltageFunctionChannel(context, slotAndSubchannelIndex, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getOffset(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionDuty(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
	int resourceIndex;
	float param;
	if (getVoltageFunctionParam(context, slotAndSubchannelIndex, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setDutyCycle(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceVoltageFunctionDutyQ(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int resourceIndex;
	if (getVoltageFunctionChannel(context, slotAndSubchannelIndex, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getDutyCycle(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionFrequency(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
	int resourceIndex;
	float param;
	if (getCurrentFunctionParam(context, slotAndSubchannelIndex, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setFrequency(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionFrequencyQ(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int resourceIndex;
	if (getCurrentFunctionChannel(context, slotAndSubchannelIndex, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getFrequency(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionPhaseshift(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
	int resourceIndex;
	float param;
	if (getCurrentFunctionParam(context, slotAndSubchannelIndex, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setPhaseShift(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionPhaseshiftQ(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int resourceIndex;
	if (getCurrentFunctionChannel(context, slotAndSubchannelIndex, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getPhaseShift(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionAmplitude(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
	int resourceIndex;
	float param;
	if (getCurrentFunctionParam(context, slotAndSubchannelIndex, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setAmplitude(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionAmplitudeQ(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int resourceIndex;
	if (getCurrentFunctionChannel(context, slotAndSubchannelIndex, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getAmplitude(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionOffset(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
	int resourceIndex;
	float param;
	if (getCurrentFunctionParam(context, slotAndSubchannelIndex, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setOffset(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionOffsetQ(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int resourceIndex;
	if (getCurrentFunctionChannel(context, slotAndSubchannelIndex, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getOffset(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionDuty(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
	int resourceIndex;
	float param;
	if (getCurrentFunctionParam(context, slotAndSubchannelIndex, resourceIndex, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!setDutyCycle(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceCurrentFunctionDutyQ(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int resourceIndex;
	if (getCurrentFunctionChannel(context, slotAndSubchannelIndex, resourceIndex) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

    float param;
    int err;
	if (!getDutyCycle(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t getFunctionParamDigital(scpi_t *context, SlotAndSubchannelIndex &slotAndSubchannelIndex, int32_t &pin, float &param) {
    auto pSlotAndSubchannelIndex = getSelectedChannel(context);
    if (!pSlotAndSubchannelIndex) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }
    slotAndSubchannelIndex = *pSlotAndSubchannelIndex;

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

scpi_result_t getFunctionChannelDigital(scpi_t *context, SlotAndSubchannelIndex &slotAndSubchannelIndex, int32_t &pin) {
    auto pSlotAndSubchannelIndex = getSelectedChannel(context);
    if (!pSlotAndSubchannelIndex) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }
    slotAndSubchannelIndex = *pSlotAndSubchannelIndex;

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
	auto slotAndSubchannelIndex = getSelectedChannel(context);
    if (!slotAndSubchannelIndex) {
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

	if (g_slots[slotAndSubchannelIndex->slotIndex]->getFunctionGeneratorResourceType(slotAndSubchannelIndex->subchannelIndex, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}

	int resourceIndex = pin - 1;

    int err;
    if (!setWaveform(*slotAndSubchannelIndex, resourceIndex, (Waveform)waveform, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionShapeQ(scpi_t *context) {
	auto slotAndSubchannelIndex = getSelectedChannel(context);
    if (!slotAndSubchannelIndex) {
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

	if (g_slots[slotAndSubchannelIndex->slotIndex]->getFunctionGeneratorResourceType(slotAndSubchannelIndex->subchannelIndex, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    Waveform waveform;
    int err;
	if (!getWaveform(*slotAndSubchannelIndex, resourceIndex, waveform, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, g_waveformChoiceDigitalOutput, waveform);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionFrequency(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int32_t pin;
	float param;
	if (getFunctionParamDigital(context, slotAndSubchannelIndex, pin, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

	if (g_slots[slotAndSubchannelIndex.slotIndex]->getFunctionGeneratorResourceType(slotAndSubchannelIndex.subchannelIndex, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    int err;
    if (!setFrequency(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionFrequencyQ(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int32_t pin;
	if (getFunctionChannelDigital(context, slotAndSubchannelIndex, pin) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

	if (g_slots[slotAndSubchannelIndex.slotIndex]->getFunctionGeneratorResourceType(slotAndSubchannelIndex.subchannelIndex, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    float param;
    int err;
	if (!getFrequency(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionPhaseshift(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int32_t pin;
	float param;
	if (getFunctionParamDigital(context, slotAndSubchannelIndex, pin, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

	if (g_slots[slotAndSubchannelIndex.slotIndex]->getFunctionGeneratorResourceType(slotAndSubchannelIndex.subchannelIndex, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    int err;
    if (!setPhaseShift(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionPhaseshiftQ(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int32_t pin;
	if (getFunctionChannelDigital(context, slotAndSubchannelIndex, pin) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

	if (g_slots[slotAndSubchannelIndex.slotIndex]->getFunctionGeneratorResourceType(slotAndSubchannelIndex.subchannelIndex, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    float param;
    int err;
	if (!getPhaseShift(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionDuty(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int32_t pin;
	float param;
	if (getFunctionParamDigital(context, slotAndSubchannelIndex, pin, param) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

	if (g_slots[slotAndSubchannelIndex.slotIndex]->getFunctionGeneratorResourceType(slotAndSubchannelIndex.subchannelIndex, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    int err;
    if (!setDutyCycle(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceDigitalFunctionDutyQ(scpi_t *context) {
	SlotAndSubchannelIndex slotAndSubchannelIndex;
    int32_t pin;
	if (getFunctionChannelDigital(context, slotAndSubchannelIndex, pin) == SCPI_RES_ERR) {
		return SCPI_RES_ERR;
	}

	if (g_slots[slotAndSubchannelIndex.slotIndex]->getFunctionGeneratorResourceType(slotAndSubchannelIndex.subchannelIndex, 0) != FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}
	
	int resourceIndex = pin - 1;

    float param;
    int err;
	if (!getDutyCycle(slotAndSubchannelIndex, resourceIndex, param, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, param);

	return SCPI_RES_OK;
}

} // namespace scpi
} // namespace psu
} // namespace eez
