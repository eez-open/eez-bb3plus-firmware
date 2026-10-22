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

#include <bb3/firmware.h>

#include <bb3/persist_conf.h>
#include <bb3/profile.h>
#include <bb3/scpi/scpi.h>
#include <bb3/trigger.h>
#include <bb3/power_channels.h>
#include <bb3/scpi/params.h>
#include <bb3/tracking/tracking.h>

namespace eez {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_outputProtectionCouple(scpi_t *context) {
    bool enable;
    if (!SCPI_ParamBool(context, &enable, TRUE)) {
        return SCPI_RES_ERR;
    }

    persist_conf::enableOutputProtectionCouple(enable);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_outputProtectionCoupleQ(scpi_t *context) {
    SCPI_ResultBool(context, persist_conf::isOutputProtectionCoupleEnabled());

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////
// Tracking

static const scpi_choice_def_t g_outputTrackChoices[] = {
    { "OFF", 0 },
    { "ALL", 1 },
    SCPI_CHOICE_LIST_END
};

// OUTPut:TRACk[:STATe] {OFF|ALL|<channel list>}: the power channels of the
// group, at least two (bb3/tracking/tracking.h)
scpi_result_t scpi_cmd_outputTrackState(scpi_t *context) {
    scpi_parameter_t param;
    if (!SCPI_Parameter(context, &param, TRUE)) {
        return SCPI_RES_ERR;
    }

    uint32_t group = 0;

    const scpi_choice_def_t *choice = nullptr;
    if (param.type == SCPI_TOKEN_PROGRAM_MNEMONIC) {
        for (const scpi_choice_def_t *c = g_outputTrackChoices; c->name; c++) {
            if (SCPI_Match(c->name, param.ptr, param.len)) {
                choice = c;
            }
        }
    }

    if (choice) {
        if (choice->tag == 1) {
            for (int i = 0; i < CH_NUM; i++) {
                group |= 1u << i;
            }
        }
    } else {
        // a channel list or CHn
        ChannelList channelList;
        if (!getChannelListFromParam(context, param, channelList, true)) {
            return SCPI_RES_ERR;
        }
        for (int i = 0; i < channelList.numChannels; i++) {
            int powerChannelIndex = power_channels::getPowerChannelIndex(channelList.channels[i]);
            if (powerChannelIndex < 0) {
                // only the power channels can be tracked
                SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
                return SCPI_RES_ERR;
            }
            group |= 1u << powerChannelIndex;
        }
    }

    int err = tracking::setGroup(group);
    if (err) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

// OUTPut:TRACk[:STATe]? [<channel list>]: for each channel if it is in the
// group
scpi_result_t scpi_cmd_outputTrackStateQ(scpi_t *context) {
    ChannelList channelList;
    if (!getChannelListParam(context, channelList, false, true)) {
        return SCPI_RES_ERR;
    }
    if (channelList.numChannels == 0) {
        SCPI_ErrorPush(context, SCPI_ERROR_MISSING_PARAMETER);
        return SCPI_RES_ERR;
    }

    for (int i = 0; i < channelList.numChannels; i++) {
        SCPI_ResultBool(context, tracking::isTracked(power_channels::getPowerChannelIndex(channelList.channels[i])));
    }

    return SCPI_RES_OK;
}

} // namespace scpi
} // namespace eez
