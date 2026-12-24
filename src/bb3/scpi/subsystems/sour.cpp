/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <eez/conf-internal.h>

#include <float.h>

#include <bb3/firmware.h>

#include <bb3/io_pins.h>
#include <bb3/list/list_program.h>
#include <bb3/profile.h>
#include <bb3/scpi/scpi.h>
#include <bb3/trigger.h>

#include <bb3/module/module-scpi-client.h>

namespace eez {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

// The limit of the power channel from the module (VOLTage:LIMit?, CURRent:LIMit?
// or POWer:LIMit?, see "SCPI used by BB3+", "Power channels" in
// docs/module_protocol.md), no limit if it can't be read.
static float getLimit(int iChannel, const char *header) {
    float value = FLT_MAX;
    modules::ScpiClient(power_channels::getChannelAddress(iChannel)).queryNumber(header, value);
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

// An empty list is an empty line, a query always has an answer.
static void resultList(scpi_t *context, const float *list, uint16_t listLength) {
    if (listLength > 0) {
        resultNumbers(context, list, listLength);
    } else {
        SCPI_ResultCharacters(context, "", 0);
    }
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
            if (SCPI_ParamErrorOccurred(context)) {
                return SCPI_RES_ERR;
            }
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
    resultList(context, list, listLength);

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
            if (SCPI_ParamErrorOccurred(context)) {
                return SCPI_RES_ERR;
            }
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
    resultList(context, list, listLength);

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
            if (SCPI_ParamErrorOccurred(context)) {
                return SCPI_RES_ERR;
            }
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
    resultList(context, list, listLength);

    return SCPI_RES_OK;
}

} // namespace scpi
} // namespace eez
