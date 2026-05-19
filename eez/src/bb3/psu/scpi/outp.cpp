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
#include <bb3/psu/trigger.h>

namespace eez {
namespace psu {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_outputModeQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultText(context, channel_dispatcher::getModeStr(slotAndSubchannelIndex));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_outputProtectionClear(scpi_t *context) {
    ChannelList channelList;
    param_channels(context, channelList);
    if (channelList.numChannels == 0) {
        return SCPI_RES_ERR;
    }

    for (int i = 0; i < channelList.numChannels; i++) {
        if (channel_dispatcher::isPowerChannel(channelList.channels[i])) {
            channel_dispatcher::clearProtection(channelList.channels[i]);
        }
    }

    return SCPI_RES_OK;
}


scpi_result_t scpi_cmd_outputState(scpi_t *context) {
    bool enable;
    if (!SCPI_ParamBool(context, &enable, TRUE)) {
        return SCPI_RES_ERR;
    }

    ChannelList channelList;
    param_channels(context, channelList);
    if (channelList.numChannels == 0) {
        return SCPI_RES_ERR;
    }

    int numChannels = 0;
    uint8_t channels[MAX_NUM_CH_IN_CH_LIST];
    for (int i = 0; i < channelList.numChannels; i++) {
        if (channel_dispatcher::isPowerChannel(channelList.channels[i])) {
            channels[numChannels++] = channel_dispatcher::getChannelIndex(channelList.channels[i]);
        } else {
            int err;
            if (!g_slots[channelList.channels[i].slotIndex]->outputEnable(channelList.channels[i].subchannelIndex, enable, &err)) {
                SCPI_ErrorPush(context, err);    
                return SCPI_RES_ERR;
            }
        }
    }

    if (numChannels > 0) {
        int err;
        if (!channel_dispatcher::outputEnable(numChannels, channels, enable, &err)) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_outputStateQ(scpi_t *context) {
    ChannelList channelList;
    param_channels(context, channelList);
    if (channelList.numChannels == 0) {
        return SCPI_RES_ERR;
    }

    for (int i = 0; i < channelList.numChannels; i++) {
        if (channel_dispatcher::isPowerChannel(channelList.channels[i])) {
            SCPI_ResultBool(context, channel_dispatcher::isOutputEnabled(channelList.channels[i]));
        } else {
            bool enabled;
            int err;
            if (!g_slots[channelList.channels[i].slotIndex]->isOutputEnabled(channelList.channels[i].subchannelIndex, enabled, &err)) {
                SCPI_ErrorPush(context, err);    
                return SCPI_RES_ERR;
            }
            SCPI_ResultBool(context, enabled);
        }
    }

    return SCPI_RES_OK;
}

static const scpi_choice_def_t outputTackChoices[] = {
    {"OFF", 0},
    {"ON",  1},
    {"ALL", 2},
    SCPI_CHOICE_LIST_END /* termination of option list */
};

scpi_result_t scpi_cmd_outputTrackState(scpi_t *context) {
    if (channel_dispatcher::getCouplingType() != channel_dispatcher::COUPLING_TYPE_NONE) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED);
        return SCPI_RES_ERR;
    }

    scpi_parameter_t parameter;
    if (!SCPI_Parameter(context, &parameter, true)) {
        return SCPI_RES_ERR;
    }

    ChannelList channelList;

    if (parameter.type == SCPI_TOKEN_DECIMAL_NUMERIC_PROGRAM_DATA || parameter.type == SCPI_TOKEN_PROGRAM_MNEMONIC) {
        int32_t outputTrackChoice;
        if (
            (parameter.type == SCPI_TOKEN_DECIMAL_NUMERIC_PROGRAM_DATA && !SCPI_ParamToInt32(context, &parameter, &outputTrackChoice)) ||
            !SCPI_ParamToChoice(context, &parameter, outputTackChoices, &outputTrackChoice)
        ) {
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return SCPI_RES_ERR;
        }

        if (outputTrackChoice != 0 && outputTrackChoice != 2) {
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return SCPI_RES_ERR;
        }

        if (outputTrackChoice == 0) {
            channel_dispatcher::setTrackingChannels(0);
            return SCPI_RES_OK;
        }

        // all power channels
        for (int channelIndex = 0; channelIndex < CH_NUM; channelIndex++) {
            int slotIndex, subchannelIndex;
            channel_dispatcher::getSlotAndSubchannelIndexFromChannelIndex(channelIndex, slotIndex, subchannelIndex);
            channelList.channels[channelIndex].slotIndex = slotIndex;
            channelList.channels[channelIndex].subchannelIndex = subchannelIndex;
        }
        channelList.numChannels = CH_NUM;
    } else {
        param_channels(context, &parameter, channelList);
    }

    if (channelList.numChannels == 0) {
        return SCPI_RES_ERR;
    }

    uint16_t channelsMask = 0;
    int numChannels = 0;
    for (int i = 0; i < channelList.numChannels; i++) {
        if (channel_dispatcher::isPowerChannel(channelList.channels[i])) {
            int err;
            if (!channel_dispatcher::isTrackingAllowed(channelList.channels[i], channel_dispatcher::getCouplingType(), &err)) {
                SCPI_ErrorPush(context, err);
                return SCPI_RES_ERR;
            }

            channelsMask |= (1 << channel_dispatcher::getChannelIndex(channelList.channels[i]));
            numChannels++;
        }
    }

    if (numChannels >= 2) {
        channel_dispatcher::setTrackingChannels(channelsMask);
    } else {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_outputTrackStateQ(scpi_t *context) {
    ChannelList channelList;
    param_channels(context, channelList);
    if (channelList.numChannels == 0) {
        return SCPI_RES_ERR;
    }

    for (int i = 0; i < channelList.numChannels; i++) {
        if (channel_dispatcher::isPowerChannel(channelList.channels[i])) {
            SCPI_ResultBool(context, channel_dispatcher::isTrackingEnabled(channelList.channels[i]));
        } else {
            SCPI_ResultBool(context, false);
        }
    }

    return SCPI_RES_OK;
}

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

scpi_result_t scpi_cmd_outputProtectionMeasure(scpi_t *context) {
    bool enable;
    if (!SCPI_ParamBool(context, &enable, TRUE)) {
        return SCPI_RES_ERR;
    }

    persist_conf::enableOutputProtectionMeasure(enable);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_outputProtectionMeasureQ(scpi_t *context) {
    SCPI_ResultBool(context, persist_conf::isOutputProtectionMeasureEnabled());

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_outputStateTriggered(scpi_t *context) {
    bool enable;
    if (!SCPI_ParamBool(context, &enable, TRUE)) {
        return SCPI_RES_ERR;
    }

    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setTriggerOutputState(slotAndSubchannelIndex, enable);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_outputStateTriggeredQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultBool(context, channel_dispatcher::getTriggerOutputState(slotAndSubchannelIndex));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_outputDprog(scpi_t *context) {
    bool enable;
    if (!SCPI_ParamBool(context, &enable, TRUE)) {
        return SCPI_RES_ERR;
    }

    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->features & CH_FEATURE_DPROG) {
        channel_dispatcher::setDprogState(slotAndSubchannelIndex, (DprogState)enable);
    } else {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_outputDprogQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    if (channel_dispatcher::getChannelParams(slotAndSubchannelIndex)->features & CH_FEATURE_DPROG) {
        SCPI_ResultBool(context, channel_dispatcher::getDprogState(slotAndSubchannelIndex));
    } else {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_outputDelayDuration(scpi_t *context) {
    scpi_number_t param;
    if (!SCPI_ParamNumber(context, scpi_special_numbers_def, &param, true)) {
        return SCPI_RES_ERR;
    }
    float duration;
    if (param.special) {
        if (param.content.tag == SCPI_NUM_MIN) {
            duration = OUTPUT_DELAY_DURATION_MIN_VALUE;
        } else if (param.content.tag == SCPI_NUM_MAX) {
            duration = OUTPUT_DELAY_DURATION_MAX_VALUE;
        } else if (param.content.tag == SCPI_NUM_DEF) {
            duration = OUTPUT_DELAY_DURATION_DEF_VALUE;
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

    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    channel_dispatcher::setOutputDelayDuration(slotAndSubchannelIndex, duration);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_outputDelayDurationQ(scpi_t *context) {
    SlotAndSubchannelIndex slotAndSubchannelIndex;
    if (!getPowerChannelFromParam(context, slotAndSubchannelIndex)) {
        return SCPI_RES_ERR;
    }

    return get_source_value(context, UNIT_SECOND, channel_dispatcher::getOutputDelayDuration(slotAndSubchannelIndex), OUTPUT_DELAY_DURATION_MIN_VALUE, OUTPUT_DELAY_DURATION_MAX_VALUE, OUTPUT_DELAY_DURATION_DEF_VALUE);
}

} // namespace scpi
} // namespace psu
} // namespace eez
