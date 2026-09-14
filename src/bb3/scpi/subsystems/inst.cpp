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

#include <bb3/module/module.h>
#include <bb3/firmware.h>
#include <bb3/power_channels.h>

#include <stdio.h>

#if OPTION_DISPLAY
#include <eez/gui/gui.h>
#endif

#include <bb3/scpi/scpi.h>

namespace eez {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

static void selectChannel(scpi_t *context, ChannelAddress &channelAddress) {
    scpi_user_context_t *userContext = (scpi_user_context_t *)context->user_context;
    userContext->selectedChannels.numChannels = 1;
    userContext->selectedChannels.channels[0] = channelAddress;
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_instrumentSelect(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
		return SCPI_RES_ERR;
    }

    if (power_channels::isPowerChannel(channelAddress)) {
        if (!checkPowerChannel(context, power_channels::getPowerChannelIndex(channelAddress))) {
            return SCPI_RES_ERR;
        }
    }

    selectChannel(context, channelAddress);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentSelectQ(scpi_t *context) {
    scpi_user_context_t *userContext = (scpi_user_context_t *)context->user_context;

	if (userContext->selectedChannels.numChannels > 0) {
		for (int i = 0; i < userContext->selectedChannels.numChannels; i++) {
			char buffer[20];
			snprintf(buffer, sizeof(buffer), "(@%d%02d)", userContext->selectedChannels.channels[i].slotIndex + 1, userContext->selectedChannels.channels[i].subchannelIndex + 1);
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

    if (power_channels::isPowerChannel(channelAddress)) {
        if (!checkPowerChannel(context, power_channels::getPowerChannelIndex(channelAddress))) {
            return SCPI_RES_ERR;
        }
    }

    selectChannel(context, channelAddress);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentNselectQ(scpi_t *context) {
    scpi_user_context_t *userContext = (scpi_user_context_t *)context->user_context;

	if (userContext->selectedChannels.numChannels > 0) {
		for (int i = 0; i < userContext->selectedChannels.numChannels; i++) {
			if (power_channels::isPowerChannel(userContext->selectedChannels.channels[i])) {
				SCPI_ResultInt(context, power_channels::getPowerChannelIndex(userContext->selectedChannels.channels[i]) + 1);
			} else {
				SCPI_ResultInt(context, 0);
			}
		}
	} else {
		SCPI_ResultInt(context, 0);
	}

    return SCPI_RES_OK;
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

    // the other channels of the modules; the power channels, listed above as
    // CHn, can be anywhere in the module channel list
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        int numChannels = g_slots[slotIndex]->getNumSubchannels();
        for (int relativeChannelIndex = 0; relativeChannelIndex < numChannels; relativeChannelIndex++) {
            int subchannelIndex = g_slots[slotIndex]->getSubchannelIndexFromRelativeChannelIndex(relativeChannelIndex);
            if (power_channels::isPowerChannel(ChannelAddress{slotIndex, subchannelIndex})) {
                continue;
            }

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
} // namespace eez
