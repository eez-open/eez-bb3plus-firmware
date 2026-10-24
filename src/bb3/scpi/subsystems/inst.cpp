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

#include <eez/gui/gui.h>

#include <bb3/scpi/scpi.h>
#include <bb3/coupling/coupling.h>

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
    // the power channel is checked by getChannelFromParam
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    selectChannel(context, channelAddress);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentSelectQ(scpi_t *context) {
    scpi_user_context_t *userContext = (scpi_user_context_t *)context->user_context;

    // only when BB3+ has no channels (*RST selects the first one)
    if (userContext->selectedChannels.numChannels == 0) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    for (int i = 0; i < userContext->selectedChannels.numChannels; i++) {
        char buffer[20];
        snprintf(buffer, sizeof(buffer), "(@%d%02d)", userContext->selectedChannels.channels[i].slotIndex + 1, userContext->selectedChannels.channels[i].channelIndex + 1);
        SCPI_ResultCharacters(context, buffer, strlen(buffer));
    }

    return SCPI_RES_OK;
}

// INSTrument:NSELect <channel number>
scpi_result_t scpi_cmd_instrumentNselect(scpi_t *context) {
    int32_t channelNumber;
    if (!SCPI_ParamInt32(context, &channelNumber, TRUE)) {
        return SCPI_RES_ERR;
    }

    ChannelAddress channelAddress;
    if (!channelNumberToChannelAddress(channelNumber, channelAddress)) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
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

    // the channel number of a power channel, 0 for the other channels
    if (userContext->selectedChannels.numChannels == 0) {
        SCPI_ResultInt(context, 0);
        return SCPI_RES_OK;
    }

    for (int i = 0; i < userContext->selectedChannels.numChannels; i++) {
        int powerChannelIndex = power_channels::getPowerChannelIndex(userContext->selectedChannels.channels[i]);
        SCPI_ResultInt(context, powerChannelIndex + 1);
    }

    return SCPI_RES_OK;
}

static void dumpCatalog(scpi_t *context, bool dumpIndex) {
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
        int numChannels = (int)g_slots[slotIndex]->numChannels;
        for (int channelIndex = 0; channelIndex < numChannels; channelIndex++) {
            if (power_channels::isPowerChannel(ChannelAddress{slotIndex, channelIndex})) {
                continue;
            }

            char channelStr[20];
            snprintf(channelStr, sizeof(channelStr), "(@%d%02d)", slotIndex + 1, channelIndex + 1);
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

////////////////////////////////////////////////////////////////////////////////
// Coupling (bb3/coupling/coupling.h)

// INSTrument:COUPle:TRACking: PARallel is the BB3 name of PAR1_2
static const scpi_choice_def_t g_couplingTypeChoices[] = {
    { "NONE", coupling::TYPE_NONE },
    { "CGND", coupling::TYPE_COMMON_GROUND },
    { "SRAil", coupling::TYPE_SPLIT_RAILS },
    { "PARallel", coupling::TYPE_PARALLEL },
    { "PAR1_2", coupling::TYPE_PARALLEL },
    { "PAR1_3", coupling::TYPE_PARALLEL_1_3 },
    { "SERies", coupling::TYPE_SERIES },
    SCPI_CHOICE_LIST_END
};

scpi_result_t scpi_cmd_instrumentCoupleTracking(scpi_t *context) {
    int32_t type;
    if (!SCPI_ParamChoice(context, g_couplingTypeChoices, &type, true)) {
        return SCPI_RES_ERR;
    }

    int err = coupling::setType((coupling::Type)type);
    if (err) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_instrumentCoupleTrackingQ(scpi_t *context) {
    // the short forms, unquoted
    static const char *const NAMES[] = { "NONE", "CGND", "SRA", "PAR1_2", "PAR1_3", "SER" };
    SCPI_ResultMnemonic(context, NAMES[coupling::getType()]);
    return SCPI_RES_OK;
}

} // namespace scpi
} // namespace eez
