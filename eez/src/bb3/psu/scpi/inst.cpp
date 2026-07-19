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

#if OPTION_DISPLAY
#include <eez/gui/gui.h>
#endif

#include <bb3/psu/calibration.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/profile.h>
#include <bb3/psu/scpi/psu.h>

namespace eez {
namespace psu {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

scpi_choice_def_t channelsCouplingChoice[] = {
    { "NONE", channel_dispatcher::COUPLING_TYPE_NONE },
    { "PARallel", channel_dispatcher::COUPLING_TYPE_PARALLEL },
    { "SERies", channel_dispatcher::COUPLING_TYPE_SERIES },
    { "CGND", channel_dispatcher::COUPLING_TYPE_COMMON_GND },
    { "SRAil", channel_dispatcher::COUPLING_TYPE_SPLIT_RAILS },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

////////////////////////////////////////////////////////////////////////////////

scpi_choice_def_t traceValueChoice[] = {
    { "VOLTage", DISPLAY_VALUE_VOLTAGE },
    { "CURRent", DISPLAY_VALUE_CURRENT },
    { "POWer", DISPLAY_VALUE_POWER },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

scpi_choice_def_t displayValueScaleChoice[] = {
    { "AUTO", DISPLAY_VALUE_SCALE_AUTO },
    { "LIMit", DISPLAY_VALUE_SCALE_LIMIT },
    { "MAXimum", DISPLAY_VALUE_SCALE_MAXIMUM },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

////////////////////////////////////////////////////////////////////////////////

static void selectChannel(scpi_t *context, ChannelAddress &channelAddress) {
    scpi_psu_t *psu_context = (scpi_psu_t *)context->user_context;
    psu_context->selectedChannels.numChannels = 1;
    psu_context->selectedChannels.channels[0] = channelAddress;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_instrumentSelect(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
		return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        if (!checkPowerChannel(context, channel_dispatcher::getPowerChannelIndex(channelAddress))) {
            return SCPI_RES_ERR;
        }
    }

    selectChannel(context, channelAddress);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentSelectQ(scpi_t *context) {
    scpi_psu_t *psu_context = (scpi_psu_t *)context->user_context;

	if (psu_context->selectedChannels.numChannels > 0) {
		for (int i = 0; i < psu_context->selectedChannels.numChannels; i++) {
			char buffer[20];
			snprintf(buffer, sizeof(buffer), "(@%d%02d)", psu_context->selectedChannels.channels[i].slotIndex + 1, psu_context->selectedChannels.channels[i].subchannelIndex + 1);
			SCPI_ResultCharacters(context, buffer, strlen(buffer));
		}
		return SCPI_RES_OK;
	} else {
		SCPI_ResultText(context, "none");

	}

    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_instrumentNselect(scpi_t *context) {
    int32_t powerChannelIndex;
    if (!SCPI_ParamInt(context, &powerChannelIndex, TRUE)) {
        return SCPI_RES_ERR;
    }

    powerChannelIndex--;

    ChannelAddress channelAddress;
    if (!absoluteChannelIndexToChannelAddress(powerChannelIndex, channelAddress)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::isPowerChannel(channelAddress)) {
        if (!checkPowerChannel(context, channel_dispatcher::getPowerChannelIndex(channelAddress))) {
            return SCPI_RES_ERR;
        }
    }

    selectChannel(context, channelAddress);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentNselectQ(scpi_t *context) {
    scpi_psu_t *psu_context = (scpi_psu_t *)context->user_context;

	if (psu_context->selectedChannels.numChannels > 0) {
		for (int i = 0; i < psu_context->selectedChannels.numChannels; i++) {
			if (channel_dispatcher::isPowerChannel(psu_context->selectedChannels.channels[i])) {
				SCPI_ResultInt(context, channel_dispatcher::getPowerChannelIndex(psu_context->selectedChannels.channels[i]) + 1);
			} else {
				SCPI_ResultInt(context, 0);
			}
		}
	} else {
		SCPI_ResultInt(context, 0);
	}

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentCoupleTracking(scpi_t *context) {
    int32_t type;
    if (!SCPI_ParamChoice(context, channelsCouplingChoice, &type, true)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!channel_dispatcher::setCouplingType((channel_dispatcher::CouplingType)type, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentCoupleTrackingQ(scpi_t *context) {
    char result[16];

    channel_dispatcher::CouplingType couplingType = channel_dispatcher::getCouplingType();
    if (couplingType == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        stringCopy(result, sizeof(result), "PARALLEL");
    } else if (couplingType == channel_dispatcher::COUPLING_TYPE_SERIES) {
        stringCopy(result, sizeof(result), "SERIES");
    } else if (couplingType == channel_dispatcher::COUPLING_TYPE_COMMON_GND) {
        stringCopy(result, sizeof(result), "CGND");
    } else if (couplingType == channel_dispatcher::COUPLING_TYPE_SPLIT_RAILS) {
        stringCopy(result, sizeof(result), "SRAIL");
    } else {
        stringCopy(result, sizeof(result), "NONE");
    }

    SCPI_ResultText(context, result);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentDisplayTrace(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getSelectedPowerChannel(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    int32_t traceNumber;
    SCPI_CommandNumbers(context, &traceNumber, 1, 1);
    if (traceNumber < 1 || traceNumber > 2) {
        SCPI_ErrorPush(context, SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE);
        return SCPI_RES_ERR;
    }

    int32_t traceValue;
    if (!SCPI_ParamChoice(context, traceValueChoice, &traceValue, true)) {
        return SCPI_RES_ERR;
    }

    int displayValueIndex = traceNumber - 1;
    int otherDisplayValueIndex = displayValueIndex == 0 ? 1 : 0;

    DisplayValue displayValues[2];
    channel_dispatcher::getDisplayValues(channelAddress, displayValues);

    if (traceValue == displayValues[otherDisplayValueIndex].type) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    displayValues[displayValueIndex].type = (DisplayValueType)traceValue;

    channel_dispatcher::setDisplayViewSettings(channelAddress, displayValues, channel_dispatcher::getYtViewRate(channelAddress));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentDisplayTraceQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getSelectedPowerChannel(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    int32_t traceNumber;
    SCPI_CommandNumbers(context, &traceNumber, 1, 1);
    if (traceNumber < 1 || traceNumber > 2) {
        SCPI_ErrorPush(context, SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE);
        return SCPI_RES_ERR;
    }

    int displayValueIndex = traceNumber - 1;
    DisplayValue displayValues[2];
    channel_dispatcher::getDisplayValues(channelAddress, displayValues);
    auto type = displayValues[displayValueIndex].type;

    char result[16];

    if (type == DISPLAY_VALUE_VOLTAGE) {
        stringCopy(result, sizeof(result), "VOLT");
    } else if (type == DISPLAY_VALUE_CURRENT) {
        stringCopy(result, sizeof(result), "CURR");
    } else {
        stringCopy(result, sizeof(result), "POW");
    }

    SCPI_ResultText(context, result);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentDisplayScale(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getSelectedPowerChannel(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    int32_t displayValueIndex;
    SCPI_CommandNumbers(context, &displayValueIndex, 1, 1);
    if (displayValueIndex < 1 || displayValueIndex > 2) {
        SCPI_ErrorPush(context, SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE);
        return SCPI_RES_ERR;
    }
	displayValueIndex--;

    scpi_parameter_t parameter;
    if (!SCPI_Parameter(context, &parameter, true)) {
        return SCPI_RES_ERR;
    }

    DisplayValue displayValues[2];
    channel_dispatcher::getDisplayValues(channelAddress, displayValues);

    if (SCPI_ParamIsNumber(&parameter, true)) {
        float range;
        if (!SCPI_ParamToFloat(context, &parameter, &range)) {
            return SCPI_RES_ERR;
        }

        if (range < 0 || range > channel_dispatcher::getDisplayValueMaxRange(channelAddress, displayValueIndex)) {
            SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
            return SCPI_RES_ERR;
        }

        displayValues[displayValueIndex].scale = DISPLAY_VALUE_SCALE_CUSTOM;
        displayValues[displayValueIndex].range = range;
    } else {
        int32_t scale;
        if (!SCPI_ParamToChoice(context, &parameter, displayValueScaleChoice, &scale)) {
            return SCPI_RES_ERR;
        }
        displayValues[displayValueIndex].scale = (DisplayValueScale)scale;
    }

    channel_dispatcher::setDisplayViewSettings(channelAddress, displayValues, channel_dispatcher::getYtViewRate(channelAddress));

#if OPTION_DISPLAY
	gui::refreshScreen();
#endif

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentDisplayScaleQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getSelectedPowerChannel(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    int32_t displayValueIndex;
    SCPI_CommandNumbers(context, &displayValueIndex, 1, 1);
    if (displayValueIndex < 1 || displayValueIndex > 2) {
        SCPI_ErrorPush(context, SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE);
        return SCPI_RES_ERR;
    }
	displayValueIndex--;

    DisplayValue displayValues[2];
    channel_dispatcher::getDisplayValues(channelAddress, displayValues);
    auto scale = displayValues[displayValueIndex].scale;

    if (scale == DISPLAY_VALUE_SCALE_MAXIMUM) {
        SCPI_ResultText(context, "MAX");
    } else if (scale == DISPLAY_VALUE_SCALE_LIMIT) {
        SCPI_ResultText(context, "LIM");
    } else if (scale == DISPLAY_VALUE_SCALE_AUTO) {
        SCPI_ResultText(context, "AUTO");
    } else {
        SCPI_ResultFloat(context, displayValues[displayValueIndex].range);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentDisplayTraceSwap(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getSelectedPowerChannel(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    DisplayValue currentDisplayValues[2];
    channel_dispatcher::getDisplayValues(channelAddress, currentDisplayValues);

    DisplayValue displayValues[2];
    displayValues[0] = currentDisplayValues[1];
    displayValues[1] = currentDisplayValues[0];

    channel_dispatcher::setDisplayViewSettings(channelAddress, displayValues, channel_dispatcher::getYtViewRate(channelAddress));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentDisplayYtRate(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getSelectedPowerChannel(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    float ytViewRate;
    if (!get_duration_param(context, ytViewRate, GUI_YT_VIEW_RATE_MIN, GUI_YT_VIEW_RATE_MAX,
                            GUI_YT_VIEW_RATE_DEFAULT)) {
        return SCPI_RES_ERR;
    }

    DisplayValue displayValues[2];
    channel_dispatcher::getDisplayValues(channelAddress, displayValues);
    channel_dispatcher::setDisplayViewSettings(channelAddress, displayValues, ytViewRate);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentDisplayYtRateQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getSelectedPowerChannel(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, channel_dispatcher::getYtViewRate(channelAddress));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentMemory(scpi_t *context) {
    // slot EEPROM is not supported
    SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_instrumentMemoryQ(scpi_t *context) {
    // slot EEPROM is not supported
    SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
    return SCPI_RES_ERR;
}

void dumpCatalog(scpi_t *context, bool dumpIndex) {
    bool catalogEmpty = true;

    if (CH_NUM > 0) {
        for (int powerChannelIndex = 0; powerChannelIndex < CH_NUM; powerChannelIndex++) {
            char channelStr[20];
            snprintf(channelStr, sizeof(channelStr), "CH%d", powerChannelIndex + 1);
            SCPI_ResultText(context, channelStr);
            if (dumpIndex) {
                SCPI_ResultInt(context, powerChannelIndex + 1);
            }
            catalogEmpty = false;
        }
    }

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        auto numPowerChannels = channel_dispatcher::getNumPowerChannels(slotIndex);
        auto numOtherChannels = channel_dispatcher::getNumOtherChannels(slotIndex);
        for (int relativeChannelIndex = numPowerChannels; relativeChannelIndex < numPowerChannels + numOtherChannels; relativeChannelIndex++) {
            int subchannelIndex = channel_dispatcher::getSubchannelIndexFromRelativeChannelIndex(slotIndex, relativeChannelIndex);

            char channelStr[20];
            snprintf(channelStr, sizeof(channelStr), "(@%d%02d)", slotIndex + 1, subchannelIndex + 1);
            SCPI_ResultText(context, channelStr);
            if (dumpIndex) {
                SCPI_ResultInt(context, 0);
            }
            catalogEmpty = false;
        }
    }

    if (catalogEmpty) {
        SCPI_ResultText(context, "");
    }

}

scpi_result_t scpi_cmd_instrumentCatalogQ(scpi_t *context) {
    dumpCatalog(context, false);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentCatalogFullQ(scpi_t *context) {
    dumpCatalog(context, true);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentCoupleTrigger(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_instrumentCoupleTriggerQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
    return SCPI_RES_ERR;
}

} // namespace scpi
} // namespace psu
} // namespace eez
