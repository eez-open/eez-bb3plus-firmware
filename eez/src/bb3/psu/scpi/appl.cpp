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

#include <stdio.h>

#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/scpi/psu.h>

namespace eez {
namespace psu {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

static scpi_choice_def_t current_or_voltage_choice[] = {
    { "CURRent", 0 }, { "VOLTage", 1 }, SCPI_CHOICE_LIST_END /* termination of option list */
};

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_apply(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromParam(context, slotAndSubchannelIndex, TRUE)) {
        return SCPI_RES_ERR;
    }

    float voltage;
    if (!get_voltage_param(context, voltage, slotAndSubchannelIndex, 0)) {
        return SCPI_RES_ERR;
    }

    bool call_set_current = false;
    float current = 0.0f;

    scpi_number_t param;
    if (!SCPI_ParamNumber(context, scpi_special_numbers_def, &param, false)) {
        if (SCPI_ParamErrorOccurred(context)) {
            return SCPI_RES_ERR;
        }
        // no CURRent parameter
    } else {
        if (!get_current_from_param(context, param, current, slotAndSubchannelIndex, 0)) {
            return SCPI_RES_ERR;
        }
        call_set_current = true;
    }

    if (channel_dispatcher::isVoltageLimitExceeded(slotAndSubchannelIndex, voltage)) {
        SCPI_ErrorPush(context, SCPI_ERROR_VOLTAGE_LIMIT_EXCEEDED);
        return SCPI_RES_ERR;
    }

    if (call_set_current && channel_dispatcher::isCurrentLimitExceeded(slotAndSubchannelIndex, current)) {
        SCPI_ErrorPush(context, SCPI_ERROR_CURRENT_LIMIT_EXCEEDED);
        return SCPI_RES_ERR;
    }

    int err;
    if (channel_dispatcher::isPowerLimitExceeded(slotAndSubchannelIndex, voltage, (call_set_current ? current : channel_dispatcher::getISet(slotAndSubchannelIndex)), &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    // set voltage
    channel_dispatcher::setVoltage(slotAndSubchannelIndex, voltage);

    // set current
    if (call_set_current) {
        channel_dispatcher::setCurrent(slotAndSubchannelIndex, current);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_applyQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromParam(context, slotAndSubchannelIndex, TRUE)) {
        return SCPI_RES_ERR;
    }

    char buffer[256] = { 0 };

    int32_t current_or_voltage;
    if (!SCPI_ParamChoice(context, current_or_voltage_choice, &current_or_voltage, FALSE)) {
        if (SCPI_ParamErrorOccurred(context)) {
            return SCPI_RES_ERR;
        }

        // return both current and voltage
        snprintf(buffer, sizeof(buffer), "CH%d:", channel_dispatcher::getPowerChannelIndex(slotAndSubchannelIndex) + 1);
        stringAppendVoltage(buffer, sizeof(buffer), channel_dispatcher::getUMax(slotAndSubchannelIndex));
        stringAppendString(buffer, sizeof(buffer), "/");
        stringAppendCurrent(buffer, sizeof(buffer), channel_dispatcher::getIMax(slotAndSubchannelIndex));
        stringAppendString(buffer, sizeof(buffer), ", ");

        stringAppendFloat(buffer, sizeof(buffer), channel_dispatcher::getUSet(slotAndSubchannelIndex));
        stringAppendString(buffer, sizeof(buffer), ", ");
        stringAppendFloat(buffer, sizeof(buffer), channel_dispatcher::getISet(slotAndSubchannelIndex));
    } else {
        if (current_or_voltage == 0) {
            // return only current
            stringAppendFloat(buffer, sizeof(buffer), channel_dispatcher::getISet(slotAndSubchannelIndex));
        } else {
            // return only voltage
            stringAppendFloat(buffer, sizeof(buffer), channel_dispatcher::getUSet(slotAndSubchannelIndex));
        }
    }

    SCPI_ResultCharacters(context, buffer, strlen(buffer));

    return SCPI_RES_OK;
}

} // namespace scpi
} // namespace psu
} // namespace eez