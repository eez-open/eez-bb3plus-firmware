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

#include <bb3/psu/psu.h>

#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/io_pins.h>
#include <bb3/psu/list_program.h>
#include <bb3/psu/profile.h>
#include <bb3/psu/scpi/psu.h>
#include <bb3/psu/trigger.h>

#include <bb3/function_generator.h>
#include <bb3/dib-generic/dib-scpi-client.h>

using namespace eez::function_generator;

namespace eez {
namespace psu {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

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

////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////////


////////////////////////////////////////////////////////////////////////////////

// the limit of the power channel from the module (VOLTage:LIMit?, CURRent:LIMit?
// or POWer:LIMit?), no limit if it can't be read
static float getLimit(int iChannel, const char *header) {
    float value = FLT_MAX;
    dib_generic::ScpiClient(power_channels::getChannelAddress(iChannel)).queryNumber(header, value);
    return value;
}

scpi_result_t scpi_cmd_sourceListCount(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }
    int iChannel = power_channels::getPowerChannelIndex(channelAddress);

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

    list::setListCount(iChannel, count);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListCountQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }
    int iChannel = power_channels::getPowerChannelIndex(channelAddress);

    SCPI_ResultInt(context, list::getListCount(iChannel));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListCurrentLevel(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }
    int iChannel = power_channels::getPowerChannelIndex(channelAddress);

    float list[MAX_LIST_LENGTH];
    uint16_t listLength = 0;

    uint16_t voltageListLength;
    float *voltageList = list::getVoltageList(iChannel, &voltageListLength);

    float iLimit = getLimit(iChannel, "CURR:LIM?");
    float pLimit = getLimit(iChannel, "POW:LIM?");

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

        if (current > iLimit) {
            SCPI_ErrorPush(context, SCPI_ERROR_CURRENT_LIMIT_EXCEEDED);
            return SCPI_RES_ERR;
        }

        if (voltageListLength > 0) {
            if (voltageList[i % voltageListLength] * current > pLimit) {
                SCPI_ErrorPush(context, SCPI_ERROR_POWER_LIMIT_EXCEEDED);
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

    list::setCurrentList(iChannel, list, listLength);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListCurrentLevelQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }
    int iChannel = power_channels::getPowerChannelIndex(channelAddress);

    uint16_t listLength;
    float *list = list::getCurrentList(iChannel, &listLength);
    SCPI_ResultArrayFloat(context, list, listLength, SCPI_FORMAT_ASCII);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListDwell(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }
    int iChannel = power_channels::getPowerChannelIndex(channelAddress);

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

    list::setDwellList(iChannel, list, listLength);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListDwellQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }
    int iChannel = power_channels::getPowerChannelIndex(channelAddress);

    uint16_t listLength;
    float *list = list::getDwellList(iChannel, &listLength);
    SCPI_ResultArrayFloat(context, list, listLength, SCPI_FORMAT_ASCII);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListVoltageLevel(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }
    int iChannel = power_channels::getPowerChannelIndex(channelAddress);

    float list[MAX_LIST_LENGTH];
    uint16_t listLength = 0;

    uint16_t currentListLength;
    float *currentList = list::getCurrentList(iChannel, &currentListLength);

    float uLimit = getLimit(iChannel, "VOLT:LIM?");
    float pLimit = getLimit(iChannel, "POW:LIM?");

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

        if (voltage > uLimit) {
            SCPI_ErrorPush(context, SCPI_ERROR_VOLTAGE_LIMIT_EXCEEDED);
            return SCPI_RES_ERR;
        }

        if (currentListLength > 0) {
            if (voltage * currentList[i % currentListLength] > pLimit) {
                SCPI_ErrorPush(context, SCPI_ERROR_POWER_LIMIT_EXCEEDED);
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

    list::setVoltageList(iChannel, list, listLength);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_sourceListVoltageLevelQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromCommandNumber(context, channelAddress)) {
        return SCPI_RES_ERR;
    }
    int iChannel = power_channels::getPowerChannelIndex(channelAddress);

    uint16_t listLength;
    float *list = list::getVoltageList(iChannel, &listLength);
    SCPI_ResultArrayFloat(context, list, listLength, SCPI_FORMAT_ASCII);

    return SCPI_RES_OK;
}

static scpi_choice_def_t g_sourceModeChoice[] = {
    { "CURRent", SOURCE_MODE_CURRENT },
    { "VOLTage", SOURCE_MODE_VOLTAGE },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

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

    if (power_channels::isPowerChannel(*channelAddress)) {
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

    if (power_channels::isPowerChannel(*channelAddress)) {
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

    if (power_channels::isPowerChannel(*channelAddress)) {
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

    if (power_channels::isPowerChannel(*channelAddress)) {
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

    if (power_channels::isPowerChannel(*channelAddress)) {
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

    if (power_channels::isPowerChannel(*channelAddress)) {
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

    if (power_channels::isPowerChannel(*channelAddress)) {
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

    if (power_channels::isPowerChannel(*channelAddress)) {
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

    if (power_channels::isPowerChannel(channelAddress)) {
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

    if (power_channels::isPowerChannel(channelAddress)) {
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

    if (power_channels::isPowerChannel(channelAddress)) {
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

    if (power_channels::isPowerChannel(channelAddress)) {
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

} // namespace scpi
} // namespace psu
} // namespace eez
