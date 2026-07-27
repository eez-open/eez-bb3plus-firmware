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
#include <bb3/psu/profile.h>
#include <bb3/psu/scpi/psu.h>

namespace eez {
namespace psu {
namespace scpi {

static scpi_choice_def_t g_senseFunctionChoice[] = {
    { "CURRent", MEASURE_MODE_CURRENT },
    { "VOLTage", MEASURE_MODE_VOLTAGE },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

scpi_result_t scpi_cmd_senseFunctionOn(scpi_t *context) {
    int32_t mode;
    if (!SCPI_ParamChoice(context, g_senseFunctionChoice, &mode, true)) {
        return SCPI_RES_ERR;
    }

    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setMeasureMode(channelAddress, (MeasureMode)mode, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseFunctionOnQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    MeasureMode mode;
    int err;
    if (!channel_dispatcher::getMeasureMode(channelAddress, mode, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, g_senseFunctionChoice, mode);

    return SCPI_RES_OK;
}

static scpi_choice_def_t currentRangeSelection[] = {
    { "LOW",  CURRENT_RANGE_SELECTION_ALWAYS_LOW },
    { "HIGH", CURRENT_RANGE_SELECTION_ALWAYS_HIGH },
    { "BEST", CURRENT_RANGE_SELECTION_USE_BOTH },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

scpi_result_t scpi_cmd_senseCurrentDcRange(scpi_t *context) {
    CurrentRangeSelectionMode mode;

    scpi_parameter_t parameter;
    if (!SCPI_Parameter(context, &parameter, true)) {
        return SCPI_RES_ERR;
    }

    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        if (SCPI_ParamIsNumber(&parameter, true)) {
            float value;
            if (!SCPI_ParamToFloat(context, &parameter, &value)) {
                return SCPI_RES_ERR;
            }
            if (value == channel_dispatcher::getLowRangeMaxCurrent(channelAddress)) {
                mode = CURRENT_RANGE_SELECTION_ALWAYS_LOW;
            } else if (value == channel_dispatcher::getHighRangeMaxCurrent(channelAddress)) {
                mode = CURRENT_RANGE_SELECTION_ALWAYS_HIGH;
            } else {
                SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
                return SCPI_RES_ERR;
            }
        } else {
            int32_t modeInt;
            if (!SCPI_ParamToChoice(context, &parameter, currentRangeSelection, &modeInt)) {
                return SCPI_RES_ERR;
            }
            mode = (CurrentRangeSelectionMode)modeInt;
        }

        if (!channel_dispatcher::hasSupportForCurrentDualRange(channelAddress)) {
            SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
            return SCPI_RES_ERR;
        }

        if (channel_dispatcher::isTrackingEnabled(channelAddress)) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }

        channel_dispatcher::setCurrentRangeSelectionMode(channelAddress, mode);
    } else {
        int32_t range;
        if (!SCPI_ParamToInt32(context, &parameter, &range)) {
			SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return SCPI_RES_ERR;
        }

        int err;
        if (!channel_dispatcher::setMeasureCurrentRange(channelAddress, range, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseCurrentDcRangeQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        if (!channel_dispatcher::hasSupportForCurrentDualRange(channelAddress)) {
            SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
            return SCPI_RES_ERR;
        }

        if (channel_dispatcher::isTrackingEnabled(channelAddress)) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
            return SCPI_RES_ERR;
        }

        CurrentRangeSelectionMode mode = channel_dispatcher::getCurrentRangeSelectionMode(channelAddress);

        if (mode == CURRENT_RANGE_SELECTION_ALWAYS_LOW) {
            SCPI_ResultFloat(context, channel_dispatcher::getLowRangeMaxCurrent(channelAddress));
        } else if (mode == CURRENT_RANGE_SELECTION_ALWAYS_HIGH) {
            SCPI_ResultFloat(context, channel_dispatcher::getHighRangeMaxCurrent(channelAddress));
        } else {
            SCPI_ResultText(context, "BEST");
        }
    } else {
        uint8_t range;
        int err;
        if (!channel_dispatcher::getMeasureCurrentRange(channelAddress, range, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }

        SCPI_ResultUInt8(context, range);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseVoltageDcRange(scpi_t *context) {
    int32_t range;
    if (!SCPI_ParamInt32(context, &range, true)) {
        return SCPI_RES_ERR;
    }

    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setMeasureVoltageRange(channelAddress, range, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseVoltageDcRangeQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    uint8_t range;
    int err;
    if (!channel_dispatcher::getMeasureVoltageRange(channelAddress, range, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultUInt8(context, range);

    return SCPI_RES_OK;
}

} // namespace scpi
} // namespace psu
} // namespace eez
