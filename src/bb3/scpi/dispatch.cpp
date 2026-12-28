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

// scpi_cmd_dispatch: callback of the commands defined by modules. Finds
// the target of the command (from the addressing rule in the metadata) and
// either calls the built-in handler or forwards the command to the module(s),
// see "SCPI transport" in docs/module_protocol.md.

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include <bb3-protocol.h>

#include <bb3/tasks.h>
#include <bb3/debug_log.h>
#include <bb3/firmware.h>
#include <bb3/persist_conf.h>
#include <bb3/power_channels.h>
#include <bb3/scpi/scpi.h>
#include <bb3/scpi/params.h>
#include <bb3/module/module.h>
#include <bb3/module/module-scpi-client.h>
#include <bb3/module/module-scpi-wire.h>
#include <bb3/scpi/registry.h>
#include <bb3/scpi/sequencing.h>
#include <bb3/tracking/tracking.h>
#include <bb3/coupling/coupling.h>

namespace eez {
namespace scpi {

using modules::ModuleScpiTransport;
using modules::ScpiCommandMetadata;
using modules::ScpiParamMetadata;
using modules::ScpiResponseItemMetadata;
using modules::ScpiWireReader;
using modules::ScpiWireWriter;
using modules::getNumSuffixes;
using modules::matchMnemonic;

namespace {

// Part of the command that goes to one module: with channel list addressing
// the channel list is split into runs of consecutive channels in the same
// slot, so the results stay in the original order.
struct Target {
    int slotIndex;
    uint8_t localChannel;
    std::vector<uint8_t> channels; // channel list addressing only
    // channel list parameter not given, channels is the selected channel
    bool channelsFromSelection;
    // a power channel of the tracking group of an addressed channel, or the other
    // one of split rails
    bool isAdded = false;
};

// The number parameter of a command is replaced with this value (the MIN or
// MAX of a tracking group)
struct NumberOverride {
    int paramIndex = -1;
    double value = 0;
};

// Parameter reading position. libscpi also counts the parameters read
// (input_count, a comma is expected before all but the first one), so both
// are saved to read the parameters again.
struct ParamState {
    scpi_param_list_t paramList;
    int_fast16_t inputCount;

    static ParamState save(scpi_t *context) {
        return ParamState{ context->param_list, context->input_count };
    }

    void restore(scpi_t *context) const {
        context->param_list = paramList;
        context->input_count = inputCount;
    }
};

enum ResolveResult {
    RESOLVE_OK,
    RESOLVE_ERROR, // error is pushed
    RESOLVE_NO_TARGET
};

////////////////////////////////////////////////////////////////////////////////

bool isSpecialNumberMnemonic(const scpi_parameter_t &param) {
    for (const scpi_choice_def_t *choice = scpi_special_numbers_def; choice->name; choice++) {
        if (matchMnemonic(choice->name, param.ptr, param.len)) {
            return true;
        }
    }
    return false;
}

bool getBoolMnemonic(const scpi_parameter_t &param, bool &value) {
    if (matchMnemonic("ON", param.ptr, param.len)) {
        value = true;
        return true;
    }
    if (matchMnemonic("OFF", param.ptr, param.len)) {
        value = false;
        return true;
    }
    return false;
}

// Reads the parameters up to and including paramIndex. Returns false if the
// parameter is not given (present is false) or on error (error is pushed).
bool readParameter(scpi_t *context, int paramIndex, scpi_parameter_t &param, bool &present) {
    for (int i = 0; i <= paramIndex; i++) {
        if (!SCPI_Parameter(context, &param, FALSE)) {
            present = false;
            return !SCPI_ParamErrorOccurred(context);
        }
    }
    present = true;
    return true;
}

ResolveResult resolveTargets(scpi_t *context, const ScpiRegistryEntry &entry, std::vector<Target> &targets) {
    const ScpiModuleProvider &firstProvider = entry.modules[0];
    const ScpiCommandMetadata *meta = firstProvider.meta;
    int index = meta->addressing.index;

    switch ((bb3_scpi_addressing_t)meta->addressing.kind) {
    case BB3_SCPI_ADDRESSING_CHANNEL_LIST_PARAM: {
        scpi_parameter_t param;
        bool present;
        if (!readParameter(context, index, param, present)) {
            return RESOLVE_ERROR;
        }

        if (!present) {
            // as in the built-in commands, the selected channel
            ChannelAddress *selectedChannel = scpi::getSelectedChannel(context);
            if (!selectedChannel) {
                return RESOLVE_NO_TARGET;
            }
            targets.push_back(Target{ selectedChannel->slotIndex, BB3_SCPI_NO_CHANNEL, { selectedChannel->channelIndex }, true });
            return RESOLVE_OK;
        }

        // another keyword (e.g. AUX of SYSTem:TEMPerature) is for the
        // built-in command of the same pattern
        if (entry.builtinCallback && param.type == SCPI_TOKEN_PROGRAM_MNEMONIC && !scpi::isChannelListMnemonic(param)) {
            return RESOLVE_NO_TARGET;
        }

        // (@...) channel list or CHn power channel, as in the built-in commands
        ChannelList channelList;
        if (!scpi::getChannelListFromParam(context, param, channelList)) {
            return RESOLVE_ERROR;
        }
        if (channelList.numChannels == 0) {
            // ALL without power channels
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return RESOLVE_ERROR;
        }

        for (int i = 0; i < channelList.numChannels; i++) {
            const ChannelAddress &channelAddress = channelList.channels[i];
            if (targets.empty() || targets.back().slotIndex != channelAddress.slotIndex) {
                targets.push_back(Target{ channelAddress.slotIndex, BB3_SCPI_NO_CHANNEL, {}, false });
            }
            targets.back().channels.push_back(channelAddress.channelIndex);
        }
        return RESOLVE_OK;
    }

    case BB3_SCPI_ADDRESSING_POWER_CHANNEL_PARAM: {
        scpi_parameter_t param;
        bool present;
        if (!readParameter(context, index, param, present)) {
            return RESOLVE_ERROR;
        }

        ChannelAddress channelAddress;
        if (present) {
            const scpi_choice_def_t *choices = nullptr;
            if ((uint32_t)index < meta->params.count) {
                choices = firstProvider.module->getEnumChoices(meta->params[index]->enumIndex);
            }

            int32_t channelNumber;
            if (choices && param.type == SCPI_TOKEN_PROGRAM_MNEMONIC) {
                if (!SCPI_ParamToChoice(context, &param, choices, &channelNumber)) {
                    return RESOLVE_ERROR;
                }
            } else if (!SCPI_ParamToInt32(context, &param, &channelNumber)) {
                return RESOLVE_ERROR;
            }

            if (!scpi::channelNumberToChannelAddress(channelNumber, channelAddress)) {
                SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
                return RESOLVE_ERROR;
            }
        } else if (!scpi::getSelectedPowerChannel(context, channelAddress)) {
            return RESOLVE_NO_TARGET;
        }

        targets.push_back(Target{ channelAddress.slotIndex, channelAddress.channelIndex, {}, false });
        return RESOLVE_OK;
    }

    case BB3_SCPI_ADDRESSING_POWER_CHANNEL_SUFFIX: {
        int32_t numbers[BB3_SCPI_MAX_SUFFIXES];
        int numSuffixes = getNumSuffixes(meta->pattern);
        SCPI_CommandNumbers(context, numbers, numSuffixes, 0);
        int32_t channelNumber = index < numSuffixes ? numbers[index] : 0;

        ChannelAddress channelAddress;
        if (channelNumber != 0) {
            if (!scpi::channelNumberToChannelAddress(channelNumber, channelAddress)) {
                SCPI_ErrorPush(context, SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE);
                return RESOLVE_ERROR;
            }
        } else {
            // without the suffix, the selected channel of any type (e.g.
            // analog output), as in the built-in commands
            ChannelAddress *selectedChannel = scpi::getSelectedChannel(context);
            if (!selectedChannel) {
                return RESOLVE_NO_TARGET;
            }
            channelAddress = *selectedChannel;
        }

        targets.push_back(Target{ channelAddress.slotIndex, channelAddress.channelIndex, {}, false });
        return RESOLVE_OK;
    }

    case BB3_SCPI_ADDRESSING_SLOT_SUFFIX: {
        int32_t numbers[BB3_SCPI_MAX_SUFFIXES];
        int numSuffixes = getNumSuffixes(meta->pattern);
        SCPI_CommandNumbers(context, numbers, numSuffixes, 0);
        int32_t slotNumber = index < numSuffixes ? numbers[index] : 0;
        if (slotNumber < 1 || slotNumber > NUM_SLOTS) {
            SCPI_ErrorPush(context, SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE);
            return RESOLVE_ERROR;
        }
        targets.push_back(Target{ slotNumber - 1, BB3_SCPI_NO_CHANNEL, {}, false });
        return RESOLVE_OK;
    }

    case BB3_SCPI_ADDRESSING_SELECTED: {
        auto userContext = (scpi::scpi_user_context_t *)context->user_context;
        if (userContext->selectedChannels.numChannels == 0) {
            return RESOLVE_NO_TARGET;
        }
        const ChannelAddress &channelAddress = userContext->selectedChannels.channels[0];
        targets.push_back(Target{ channelAddress.slotIndex, channelAddress.channelIndex, {}, false });
        return RESOLVE_OK;
    }

    case BB3_SCPI_ADDRESSING_MODULE: {
        // the only module that has this command or the module of the
        // selected channel
        if (entry.modules.size() == 1) {
            targets.push_back(Target{ firstProvider.module->slotIndex, BB3_SCPI_NO_CHANNEL, {}, false });
            return RESOLVE_OK;
        }
        auto userContext = (scpi::scpi_user_context_t *)context->user_context;
        if (userContext->selectedChannels.numChannels == 0) {
            return RESOLVE_NO_TARGET;
        }
        targets.push_back(Target{ userContext->selectedChannels.channels[0].slotIndex, BB3_SCPI_NO_CHANNEL, {}, false });
        return RESOLVE_OK;
    }

    case BB3_SCPI_ADDRESSING_BB3:
        // not in the command tree (registry.cpp)
        break;
    }

    return RESOLVE_NO_TARGET;
}

////////////////////////////////////////////////////////////////////////////////

bool hasWireType(const ScpiParamMetadata &paramMeta, bb3_scpi_wire_type_t wireType) {
    return modules::hasWireType(paramMeta.wireTypeMask, wireType);
}

// Encodes the next parameter as wire type + value. present is false if
// there are no more parameters. Returns false on error (error is pushed).
bool encodeValue(scpi_t *context, const ScpiModuleProvider &provider, const ScpiParamMetadata &paramMeta,
    bool isAddressingChannelList, const Target &target, ScpiWireWriter &w, bool &present
) {
    ParamState before = ParamState::save(context);

    scpi_parameter_t param;
    if (!SCPI_Parameter(context, &param, FALSE)) {
        present = false;
        return !SCPI_ParamErrorOccurred(context);
    }
    present = true;

    // (@...) channel list or, as in the built-in commands, CHn or ALL power
    // channel mnemonic
    if (
        hasWireType(paramMeta, BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) &&
        (
            param.type == SCPI_TOKEN_PROGRAM_EXPRESSION ||
            (param.type == SCPI_TOKEN_PROGRAM_MNEMONIC && (isAddressingChannelList || !hasWireType(paramMeta, BB3_SCPI_WIRE_TYPE_CHOICE)))
        )
    ) {
        std::vector<uint8_t> channels;
        if (isAddressingChannelList) {
            channels = target.channels;
        } else {
            ChannelList channelList;
            if (!scpi::getChannelListFromParam(context, param, channelList)) {
                return false;
            }
            if (channelList.numChannels == 0) {
                // ALL without power channels
                SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
                return false;
            }
            for (int i = 0; i < channelList.numChannels; i++) {
                if (channelList.channels[i].slotIndex != target.slotIndex) {
                    SCPI_ErrorPush(context, SCPI_ERROR_SETTINGS_CONFLICT);
                    return false;
                }
                channels.push_back(channelList.channels[i].channelIndex);
            }
        }
        if (channels.size() > 255) {
            SCPI_ErrorPush(context, SCPI_ERROR_TOO_MUCH_DATA);
            return false;
        }
        w.u8(BB3_SCPI_WIRE_TYPE_CHANNEL_LIST);
        w.u8((uint8_t)channels.size());
        w.bytes(channels.data(), channels.size());
        return true;
    }

    bool isNumber = SCPI_ParamIsNumber(&param, TRUE) ? true : false;
    bool isMnemonic = param.type == SCPI_TOKEN_PROGRAM_MNEMONIC;
    bool boolValue;

    // only NUMBER has a unit
    bool hasSuffix = param.type == SCPI_TOKEN_DECIMAL_NUMERIC_PROGRAM_DATA_WITH_SUFFIX;
    if (hasSuffix && !hasWireType(paramMeta, BB3_SCPI_WIRE_TYPE_NUMBER)) {
        SCPI_ErrorPush(context, SCPI_ERROR_INVALID_SUFFIX);
        return false;
    }

    if (
        hasWireType(paramMeta, BB3_SCPI_WIRE_TYPE_NUMBER) &&
        (isNumber || (isMnemonic && paramMeta.specialMask && isSpecialNumberMnemonic(param)))
    ) {
        // read it again as number, with unit and special values
        before.restore(context);
        scpi_number_t number;
        if (!SCPI_ParamNumber(context, scpi_special_numbers_def, &number, TRUE)) {
            return false;
        }

        if (number.special) {
            if (!(paramMeta.specialMask & (1 << number.content.tag))) {
                SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
                return false;
            }
            w.u8(BB3_SCPI_WIRE_TYPE_NUMBER);
            w.u8((uint8_t)number.content.tag);
            w.f64(0);
        } else {
            if (number.unit != SCPI_UNIT_NONE && number.unit != paramMeta.unit) {
                SCPI_ErrorPush(context, SCPI_ERROR_INVALID_SUFFIX);
                return false;
            }
            w.u8(BB3_SCPI_WIRE_TYPE_NUMBER);
            w.u8(BB3_SCPI_NUMBER_VALUE);
            w.f64(number.content.value);
        }
        return true;
    }

    if (isNumber && hasWireType(paramMeta, BB3_SCPI_WIRE_TYPE_INT32)) {
        int32_t value;
        if (!SCPI_ParamToInt32(context, &param, &value)) {
            return false;
        }
        w.u8(BB3_SCPI_WIRE_TYPE_INT32);
        w.i32(value);
        return true;
    }

    if (hasWireType(paramMeta, BB3_SCPI_WIRE_TYPE_BOOL)) {
        if (isNumber) {
            int32_t value;
            if (!SCPI_ParamToInt32(context, &param, &value)) {
                return false;
            }
            w.u8(BB3_SCPI_WIRE_TYPE_BOOL);
            w.u8(value ? 1 : 0);
            return true;
        }
        if (isMnemonic && getBoolMnemonic(param, boolValue)) {
            w.u8(BB3_SCPI_WIRE_TYPE_BOOL);
            w.u8(boolValue ? 1 : 0);
            return true;
        }
    }

    if (isMnemonic && hasWireType(paramMeta, BB3_SCPI_WIRE_TYPE_CHOICE)) {
        const scpi_choice_def_t *choices = provider.module->getEnumChoices(paramMeta.enumIndex);
        if (!choices) {
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return false;
        }
        int32_t value;
        if (!SCPI_ParamToChoice(context, &param, choices, &value)) {
            return false;
        }
        w.u8(BB3_SCPI_WIRE_TYPE_CHOICE);
        w.i32(value);
        return true;
    }

    if (
        (param.type == SCPI_TOKEN_DOUBLE_QUOTE_PROGRAM_DATA || param.type == SCPI_TOKEN_SINGLE_QUOTE_PROGRAM_DATA) &&
        hasWireType(paramMeta, BB3_SCPI_WIRE_TYPE_STRING)
    ) {
        before.restore(context);
        const char *text;
        size_t length;
        if (!SCPI_ParamCharacters(context, &text, &length, TRUE)) {
            return false;
        }
        if (length > 0xFFFF) {
            SCPI_ErrorPush(context, SCPI_ERROR_TOO_MUCH_DATA);
            return false;
        }
        w.u8(BB3_SCPI_WIRE_TYPE_STRING);
        w.u16((uint16_t)length);
        w.bytes(text, length);
        return true;
    }

    if (param.type == SCPI_TOKEN_ARBITRARY_BLOCK_PROGRAM_DATA && hasWireType(paramMeta, BB3_SCPI_WIRE_TYPE_BLOCK)) {
        before.restore(context);
        const char *data;
        size_t length;
        if (!SCPI_ParamArbitraryBlock(context, &data, &length, TRUE)) {
            return false;
        }
        w.u8(BB3_SCPI_WIRE_TYPE_BLOCK);
        w.u32((uint32_t)length);
        w.bytes(data, length);
        return true;
    }

    if (hasWireType(paramMeta, BB3_SCPI_WIRE_TYPE_RAW)) {
        if (param.len > 0xFFFF) {
            SCPI_ErrorPush(context, SCPI_ERROR_TOO_MUCH_DATA);
            return false;
        }
        w.u8(BB3_SCPI_WIRE_TYPE_RAW);
        w.u16((uint16_t)param.len);
        w.bytes(param.ptr, param.len);
        return true;
    }

    SCPI_ErrorPush(context, SCPI_ERROR_DATA_TYPE_ERROR);
    return false;
}

// The header suffix numbers of the command being executed, matched with the
// pattern (of the provider, it can differ from the pattern of the entry for
// a channel of the tracking group in another module)
void getCommandNumbers(scpi_t *context, const char *pattern, int32_t *numbers, int numSuffixes) {
    const scpi_command_t *command = context->param_list.cmd;
    scpi_command_t providerCommand = *command;
    providerCommand.pattern = pattern;
    context->param_list.cmd = &providerCommand;
    SCPI_CommandNumbers(context, numbers, numSuffixes, 1);
    context->param_list.cmd = command;
}

// The command id, the channel and the header suffixes, except the one used for
// addressing, of a request. pattern gives the suffixes.
void encodeRequestHeader(scpi_t *context, uint16_t commandId, const ScpiCommandMetadata *meta, const char *pattern, const Target &target, ScpiWireWriter &w) {
    bb3_scpi_addressing_t addressingKind = (bb3_scpi_addressing_t)meta->addressing.kind;
    int addressingIndex = meta->addressing.index;

    w.u16(commandId);
    w.u8(target.localChannel);

    int32_t numbers[BB3_SCPI_MAX_SUFFIXES];
    int numSuffixes = getNumSuffixes(pattern);
    getCommandNumbers(context, pattern, numbers, numSuffixes);
    bool isAddressingSuffix =
        addressingKind == BB3_SCPI_ADDRESSING_POWER_CHANNEL_SUFFIX ||
        addressingKind == BB3_SCPI_ADDRESSING_SLOT_SUFFIX;
    w.u8((uint8_t)(isAddressingSuffix && addressingIndex < numSuffixes ? numSuffixes - 1 : numSuffixes));
    for (int i = 0; i < numSuffixes; i++) {
        if (!(isAddressingSuffix && i == addressingIndex)) {
            w.i32(numbers[i]);
        }
    }
}

bool encodeRequest(scpi_t *context, const ScpiModuleProvider &provider, const Target &target, const NumberOverride &numberOverride, std::vector<uint8_t> &request) {
    const ScpiCommandMetadata *meta = provider.meta;
    bb3_scpi_addressing_t addressingKind = (bb3_scpi_addressing_t)meta->addressing.kind;
    int addressingIndex = meta->addressing.index;

    ScpiWireWriter w{ request };
    encodeRequestHeader(context, provider.commandId, meta, meta->pattern, target, w);

    uint32_t numParams = meta->params.count;
    w.u8((uint8_t)numParams);

    for (uint32_t i = 0; i < numParams; i++) {
        const ScpiParamMetadata &paramMeta = *meta->params[i];
        bool isOptional = (paramMeta.flags & modules::SCPI_PARAM_FLAG_OPTIONAL) != 0;

        if ((int)i == numberOverride.paramIndex) {
            scpi_parameter_t param;
            if (!SCPI_Parameter(context, &param, FALSE) && SCPI_ParamErrorOccurred(context)) {
                return false;
            }
            w.u8(BB3_SCPI_WIRE_TYPE_NUMBER);
            w.u8(BB3_SCPI_NUMBER_VALUE);
            w.f64(numberOverride.value);
            continue;
        }

        if (addressingKind == BB3_SCPI_ADDRESSING_POWER_CHANNEL_PARAM && (int)i == addressingIndex) {
            // the channel is in local_channel
            scpi_parameter_t param;
            if (!SCPI_Parameter(context, &param, FALSE) && SCPI_ParamErrorOccurred(context)) {
                return false;
            }
            w.u8(BB3_SCPI_WIRE_TYPE_NONE);
            continue;
        }

        if (paramMeta.flags & modules::SCPI_PARAM_FLAG_CALIBRATION_PASSWORD) {
            // the module gets only the result of the check
            if (!scpi::checkPassword(context, persist_conf::PASSWORD_TYPE_CALIBRATION)) {
                return false;
            }
            w.u8(BB3_SCPI_WIRE_TYPE_NONE);
            continue;
        }

        bool isAddressingChannelList = addressingKind == BB3_SCPI_ADDRESSING_CHANNEL_LIST_PARAM && (int)i == addressingIndex;

        if (isAddressingChannelList && target.channelsFromSelection) {
            // parameter not given, the module gets the selected channel
            w.u8(BB3_SCPI_WIRE_TYPE_CHANNEL_LIST);
            w.u8((uint8_t)target.channels.size());
            w.bytes(target.channels.data(), target.channels.size());
            continue;
        }

        if (paramMeta.flags & modules::SCPI_PARAM_FLAG_LIST) {
            // all the remaining parameters
            size_t listPos = request.size();
            w.u8(BB3_SCPI_WIRE_TYPE_LIST);
            w.u16(0);
            uint16_t count = 0;
            for (;;) {
                bool present;
                if (!encodeValue(context, provider, paramMeta, false, target, w, present)) {
                    return false;
                }
                if (!present) {
                    break;
                }
                if (count == 0xFFFF) {
                    SCPI_ErrorPush(context, SCPI_ERROR_TOO_MUCH_DATA);
                    return false;
                }
                count++;
            }
            if (count == 0) {
                if (!isOptional) {
                    SCPI_ErrorPush(context, SCPI_ERROR_MISSING_PARAMETER);
                    return false;
                }
                request.resize(listPos);
                w.u8(BB3_SCPI_WIRE_TYPE_NONE);
            } else {
                memcpy(request.data() + listPos + 1, &count, sizeof(count));
            }
            continue;
        }

        bool present;
        if (!encodeValue(context, provider, paramMeta, isAddressingChannelList, target, w, present)) {
            return false;
        }
        if (!present) {
            if (!isOptional) {
                SCPI_ErrorPush(context, SCPI_ERROR_MISSING_PARAMETER);
                return false;
            }
            w.u8(BB3_SCPI_WIRE_TYPE_NONE);
        }
    }

    scpi_parameter_t extra;
    if (SCPI_Parameter(context, &extra, FALSE)) {
        SCPI_ErrorPush(context, SCPI_ERROR_PARAMETER_NOT_ALLOWED);
        return false;
    }
    if (SCPI_ParamErrorOccurred(context)) {
        return false;
    }

    return true;
}

// The channel of the target for its errors (scpi::pushError), the first one
// of a channel list, -1 if none.
int getTargetChannelIndex(const Target &target) {
    return target.localChannel != BB3_SCPI_NO_CHANNEL ? target.localChannel : !target.channels.empty() ? target.channels[0] : -1;
}

// Pushes the module errors and writes the results, numValues is incremented
// by their number. Returns false if there was an error.
bool decodeResponse(scpi_t *context, const ScpiModuleProvider &provider, const Target &target, const std::vector<uint8_t> &response, int &numValues) {
    const ScpiCommandMetadata *meta = provider.meta;

    ScpiWireReader r{ response.data(), response.data() + response.size() };

    uint8_t numErrors;
    if (!r.bytes(&numErrors, sizeof(numErrors))) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_ERROR);
        return false;
    }
    for (uint8_t i = 0; i < numErrors; i++) {
        int16_t error;
        if (!r.bytes(&error, sizeof(error))) {
            SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_ERROR);
            return false;
        }
        pushError(context, error, target.slotIndex, getTargetChannelIndex(target));
    }

    uint16_t numItems;
    if (!r.bytes(&numItems, sizeof(numItems))) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_ERROR);
        return false;
    }

    for (uint16_t i = 0; i < numItems; i++) {
        // the last response item can be a list, it is used for the rest
        const ScpiResponseItemMetadata *itemMeta = nullptr;
        if (meta->response.count > 0) {
            itemMeta = meta->response[i < meta->response.count ? i : meta->response.count - 1];
        }

        uint8_t type;
        if (!r.bytes(&type, sizeof(type))) {
            SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_ERROR);
            return false;
        }

        bool ok = true;
        switch (type) {
        case BB3_SCPI_WIRE_TYPE_INT32: {
            int32_t value = 0;
            ok = r.bytes(&value, sizeof(value));
            if (ok) {
                SCPI_ResultInt32(context, value);
            }
            break;
        }
        case BB3_SCPI_WIRE_TYPE_NUMBER: {
            uint8_t special = 0;
            double value = 0;
            ok = r.bytes(&special, sizeof(special)) && r.bytes(&value, sizeof(value));
            if (ok) {
                scpi::resultNumber(context, value);
            }
            break;
        }
        case BB3_SCPI_WIRE_TYPE_BOOL: {
            uint8_t value = 0;
            ok = r.bytes(&value, sizeof(value));
            if (ok) {
                SCPI_ResultBool(context, value ? TRUE : FALSE);
            }
            break;
        }
        case BB3_SCPI_WIRE_TYPE_CHOICE: {
            int32_t value = 0;
            ok = r.bytes(&value, sizeof(value));
            if (ok) {
                // short form of the enum member name, as the built-in commands
                const char *name = itemMeta ? provider.module->getEnumMemberName(itemMeta->enumIndex, value) : nullptr;
                if (name) {
                    scpi::resultChoiceName(context, provider.module->getEnumChoices(itemMeta->enumIndex), value);
                } else {
                    SCPI_ResultInt32(context, value);
                }
            }
            break;
        }
        case BB3_SCPI_WIRE_TYPE_STRING:
        case BB3_SCPI_WIRE_TYPE_RAW: {
            uint16_t length = 0;
            const uint8_t *data = nullptr;
            ok = r.bytes(&length, sizeof(length)) && r.skip(length, data);
            if (ok) {
                if (type == BB3_SCPI_WIRE_TYPE_STRING) {
                    std::string text((const char *)data, length);
                    SCPI_ResultText(context, text.c_str());
                } else {
                    SCPI_ResultCharacters(context, (const char *)data, length);
                }
            }
            break;
        }
        case BB3_SCPI_WIRE_TYPE_BLOCK: {
            uint32_t length = 0;
            const uint8_t *data = nullptr;
            ok = r.bytes(&length, sizeof(length)) && r.skip(length, data);
            if (ok) {
                SCPI_ResultArbitraryBlock(context, data, length);
            }
            break;
        }
        default:
            ok = false;
            break;
        }

        if (!ok) {
            SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_ERROR);
            return false;
        }

        numValues++;
    }

    return numErrors == 0;
}

// The provider of the command in the slot, nullptr if none. The module in the
// slot can have the command with another pattern (e.g. without the optional
// parts) when libscpi matched the pattern of another module first.
const ScpiModuleProvider *findProvider(scpi_t *context, const ScpiRegistryEntry &entry, int slotIndex) {
    const ScpiModuleProvider *provider = entry.findModuleProvider(slotIndex);
    if (!provider) {
        provider = findModuleProviderByHeader(context, slotIndex);
        const ScpiCommandMetadata *meta = entry.modules[0].meta;
        if (provider && (provider->meta->addressing.kind != meta->addressing.kind || provider->meta->addressing.index != meta->addressing.index)) {
            provider = nullptr;
        }
    }
    return provider;
}

////////////////////////////////////////////////////////////////////////////////
// Tracking (bb3/tracking/tracking.h)

// The power channels of the target, bit n - 1 for CHn
uint32_t getTargetPowerChannels(const Target &target) {
    uint32_t powerChannels = 0;
    auto add = [&](int channelIndex) {
        int powerChannelIndex = power_channels::getPowerChannelIndex(ChannelAddress(target.slotIndex, channelIndex));
        if (powerChannelIndex >= 0) {
            powerChannels |= 1u << powerChannelIndex;
        }
    };
    if (target.localChannel != BB3_SCPI_NO_CHANNEL) {
        add(target.localChannel);
    } else {
        for (uint8_t channelIndex : target.channels) {
            add(channelIndex);
        }
    }
    return powerChannels;
}

// A command that changes a tracked power channel: refused (313) or the other
// channels of the group are added to the targets (groupAdded). The command that
// switches one of the split rails: the other one is added. Returns false on error
// (it is pushed).
bool addGroupTargets(scpi_t *context, const ScpiRegistryEntry &entry, std::vector<Target> &targets, bool &groupAdded) {
    groupAdded = false;

    uint32_t group = tracking::getGroup();
    if (group == 0 && coupling::getSplitRailsChannels() == 0) {
        return true;
    }

    uint32_t addressed = 0;
    bool trackGroup = false;
    for (const auto &target : targets) {
        uint32_t powerChannels = getTargetPowerChannels(target);
        addressed |= powerChannels;

        const ScpiModuleProvider *provider = findProvider(context, entry, target.slotIndex);
        if (!provider || (powerChannels & group) == 0) {
            continue;
        }
        uint16_t flags = provider->meta->flags;
        if (flags & modules::SCPI_COMMAND_FLAG_QUERY) {
            continue;
        }
        if (flags & modules::SCPI_COMMAND_FLAG_TRACKING_REFUSED) {
            SCPI_ErrorPush(context, SCPI_ERROR_EXECUTE_ERROR_IN_TRACKING_MODE);
            return false;
        }
        if (flags & modules::SCPI_COMMAND_FLAG_TRACKING_GROUP) {
            trackGroup = true;
        }
    }

    uint32_t powerChannels = coupling::addSplitRailsChannels(entry.pattern, addressed);
    if (trackGroup || (powerChannels != addressed && (powerChannels & group))) {
        powerChannels = coupling::addSplitRailsChannels(entry.pattern, powerChannels | group);
    }
    if (powerChannels == addressed) {
        return true;
    }

    bool isChannelList = entry.modules[0].meta->addressing.kind == BB3_SCPI_ADDRESSING_CHANNEL_LIST_PARAM;
    bool channelsFromSelection = targets[0].channelsFromSelection;
    for (int i = 0; i < CH_NUM; i++) {
        int slotIndex;
        int channelIndex;
        if ((powerChannels & (1u << i)) && !(addressed & (1u << i)) && power_channels::getChannelAddress(i, slotIndex, channelIndex)) {
            Target target;
            target.slotIndex = slotIndex;
            if (isChannelList) {
                target.localChannel = BB3_SCPI_NO_CHANNEL;
                target.channels.push_back((uint8_t)channelIndex);
                target.channelsFromSelection = channelsFromSelection;
            } else {
                target.localChannel = (uint8_t)channelIndex;
                target.channelsFromSelection = false;
            }
            target.isAdded = true;
            targets.push_back(target);
            groupAdded = true;
        }
    }

    return true;
}

// The first number parameter of the command that is not the addressing one,
// -1 if none
int getNumberParamIndex(const ScpiCommandMetadata *meta) {
    bb3_scpi_addressing_t addressingKind = (bb3_scpi_addressing_t)meta->addressing.kind;
    bool hasAddressingParam =
        addressingKind == BB3_SCPI_ADDRESSING_POWER_CHANNEL_PARAM ||
        addressingKind == BB3_SCPI_ADDRESSING_CHANNEL_LIST_PARAM;
    for (uint32_t i = 0; i < meta->params.count; i++) {
        if (hasAddressingParam && (int)i == meta->addressing.index) {
            continue;
        }
        if (hasWireType(*meta->params[i], BB3_SCPI_WIRE_TYPE_NUMBER)) {
            return (int)i;
        }
    }
    return -1;
}

// The MIN or MAX (special) of the number parameter of the command for the
// target, from the query of the command (its pattern + "?") with the special
// value. false if the module can't tell.
bool queryLimit(scpi_t *context, const ScpiModuleProvider &provider, ModuleScpiTransport *transport, const Target &target, scpi_special_number_t special, double &value) {
    const modules::Metadata *metadata = provider.module->metadata;
    std::string queryPattern = std::string(provider.meta->pattern) + "?";

    uint16_t queryCommandId = 0;
    const ScpiCommandMetadata *queryMeta = nullptr;
    for (uint32_t commandId = 0; commandId < metadata->scpiCommands.count; commandId++) {
        const ScpiCommandMetadata *meta = metadata->scpiCommands[commandId];
        if (meta->pattern && queryPattern == (const char *)meta->pattern) {
            queryCommandId = (uint16_t)commandId;
            queryMeta = meta;
            break;
        }
    }
    if (!queryMeta || queryMeta->addressing.kind != provider.meta->addressing.kind) {
        return false;
    }

    int numberParamIndex = getNumberParamIndex(queryMeta);
    if (numberParamIndex < 0 || !(queryMeta->params[numberParamIndex]->specialMask & (1 << special))) {
        return false;
    }

    std::vector<uint8_t> request;
    ScpiWireWriter w{ request };
    // the suffixes of the header, matched with the pattern of the command
    encodeRequestHeader(context, queryCommandId, queryMeta, provider.meta->pattern, target, w);
    w.u8((uint8_t)queryMeta->params.count);
    for (uint32_t i = 0; i < queryMeta->params.count; i++) {
        const ScpiParamMetadata &paramMeta = *queryMeta->params[i];
        if ((int)i == numberParamIndex) {
            w.u8(BB3_SCPI_WIRE_TYPE_NUMBER);
            w.u8((uint8_t)special);
            w.f64(0);
        } else if (queryMeta->addressing.kind == BB3_SCPI_ADDRESSING_CHANNEL_LIST_PARAM && (int)i == queryMeta->addressing.index) {
            w.u8(BB3_SCPI_WIRE_TYPE_CHANNEL_LIST);
            w.u8((uint8_t)target.channels.size());
            w.bytes(target.channels.data(), target.channels.size());
        } else if (paramMeta.flags & modules::SCPI_PARAM_FLAG_OPTIONAL) {
            w.u8(BB3_SCPI_WIRE_TYPE_NONE);
        } else {
            return false;
        }
    }

    std::vector<uint8_t> response;
    if (transport->transact(request, queryMeta->timeoutMs, response) != ModuleScpiTransport::RESULT_OK) {
        return false;
    }

    ScpiWireReader r{ response.data(), response.data() + response.size() };
    uint8_t numErrors;
    uint16_t numItems;
    uint8_t type;
    uint8_t specialValue;
    if (
        !r.bytes(&numErrors, sizeof(numErrors)) || numErrors != 0 ||
        !r.bytes(&numItems, sizeof(numItems)) || numItems == 0 ||
        !r.bytes(&type, sizeof(type)) || type != BB3_SCPI_WIRE_TYPE_NUMBER ||
        !r.bytes(&specialValue, sizeof(specialValue)) || !r.bytes(&value, sizeof(value))
    ) {
        return false;
    }
    return true;
}

// The number parameter of a command sent to a tracking group of modules of
// different types is checked against the range of every channel before
// anything is sent, MIN and MAX are the highest MIN and the lowest MAX of the
// group. Returns false on error (it is pushed).
bool checkTrackingRange(scpi_t *context, const std::vector<Target> &targets, const std::vector<const ScpiModuleProvider *> &providers,
    const std::vector<ModuleScpiTransport *> &transports, NumberOverride &numberOverride
) {
    bool differentTypes = false;
    for (const auto *provider : providers) {
        if (provider->module->metadata->moduleType != providers[0]->module->metadata->moduleType) {
            differentTypes = true;
        }
    }
    if (!differentTypes) {
        return true;
    }

    // the parameter as given
    int paramIndex = getNumberParamIndex(providers[0]->meta);
    if (paramIndex < 0) {
        return true;
    }
    scpi_parameter_t param;
    bool present;
    if (paramIndex > 0 && !readParameter(context, paramIndex - 1, param, present)) {
        return false;
    }
    scpi_number_t number;
    if (!SCPI_ParamNumber(context, scpi_special_numbers_def, &number, FALSE)) {
        // not given: nothing to check, the encoder reports it if it is
        // mandatory; not a number: the error is pushed
        return !SCPI_ParamErrorOccurred(context);
    }
    if (number.special && number.content.tag != SCPI_NUM_MIN && number.content.tag != SCPI_NUM_MAX) {
        // DEF, UP, DOWN: each channel by itself
        return true;
    }

    double low = -INFINITY;
    double high = INFINITY;
    for (size_t i = 0; i < targets.size(); i++) {
        double min;
        double max;
        if (queryLimit(context, *providers[i], transports[i], targets[i], SCPI_NUM_MIN, min) && queryLimit(context, *providers[i], transports[i], targets[i], SCPI_NUM_MAX, max)) {
            if (min > low) {
                low = min;
            }
            if (max < high) {
                high = max;
            }
        }
    }

    if (number.special) {
        double limit = number.content.tag == SCPI_NUM_MIN ? low : high;
        if (isfinite(limit)) {
            numberOverride.paramIndex = paramIndex;
            numberOverride.value = limit;
        }
        return true;
    }

    double value = number.content.value;
    double tolerance = 1E-6 * (isfinite(high) && fabs(high) > 1 ? fabs(high) : 1);
    if (value < low - tolerance || value > high + tolerance) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return false;
    }
    return true;
}

} // namespace

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_dispatch(scpi_t *context) {
    const ScpiRegistryEntry *entry = getCurrentEntry(context);
    if (!entry || entry->modules.empty()) {
        SCPI_ErrorPush(context, SCPI_ERROR_SYSTEM_ERROR);
        return SCPI_RES_ERR;
    }

    // parameters are read again by the built-in handler or the encoder
    ParamState start = ParamState::save(context);

    std::vector<Target> targets;
    ResolveResult resolveResult = resolveTargets(context, *entry, targets);
    if (resolveResult == RESOLVE_ERROR) {
        return SCPI_RES_ERR;
    }

    // the leader and the follower of a coupling refuse some commands, every
    // coupled module the calibration
    bool calibration = strncmp(entry->pattern, "CAL", 3) == 0;
    for (const auto &target : targets) {
        const ScpiModuleProvider *provider = findProvider(context, *entry, target.slotIndex);
        int err = provider ? coupling::checkCommand(target.slotIndex, provider->meta->flags) : 0;
        if (!err && provider && calibration && !(provider->meta->flags & modules::SCPI_COMMAND_FLAG_QUERY)) {
            err = coupling::checkCalibration(target.slotIndex);
        }
        if (err) {
            SCPI_ErrorPush(context, err);
            return SCPI_RES_ERR;
        }
    }

    // a command for a tracked power channel goes to the whole group, the output
    // state of one of the split rails to both
    bool groupAdded = false;
    if (!addGroupTargets(context, *entry, targets, groupAdded)) {
        return SCPI_RES_ERR;
    }

    // all the targets must be modules that define this command, or none
    std::vector<const ScpiModuleProvider *> providers;
    std::vector<ModuleScpiTransport *> transports;
    for (size_t i = 0; i < targets.size();) {
        const Target &target = targets[i];
        const ScpiModuleProvider *provider = findProvider(context, *entry, target.slotIndex);
        if (target.isAdded) {
            // left out if its module has no such tracked setting
            if (!provider || !(provider->meta->flags & modules::SCPI_COMMAND_FLAG_TRACKING_GROUP)) {
                targets.erase(targets.begin() + i);
                continue;
            }
        }
        ModuleScpiTransport *transport = provider ? modules::getScpiTransport(target.slotIndex) : nullptr;
        if (provider && transport) {
            providers.push_back(provider);
            transports.push_back(transport);
        }
        i++;
    }

    if (providers.empty()) {
        if (entry->builtinCallback) {
            start.restore(context);
            return runBuiltin(context, entry->builtinCallback);
        }
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    if (providers.size() != targets.size()) {
        SCPI_ErrorPush(context, SCPI_ERROR_SETTINGS_CONFLICT);
        return SCPI_RES_ERR;
    }

    // Control thread exchanges the frames with the modules, it can't wait for
    // the response
    if (isControlThread()) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    // the number is checked against the range of every channel of the tracking
    // group before anything is sent
    NumberOverride numberOverride;
    if (groupAdded) {
        start.restore(context);
        if (!checkTrackingRange(context, targets, providers, transports, numberOverride)) {
            return SCPI_RES_ERR;
        }
    }

    bool ok = true;
    int numValues = 0;

    // the command is applied by all the target modules at the same time, on
    // the sync sent after it (also a command sent to a tracking group)
    // (the sync is a pending operation of the context, for *OPC)
    struct SyncGroup {
        scpi_t *context;
        bool active;
        bool slots[NUM_SLOTS] = {};
        SyncGroup(scpi_t *context_, bool active_) : context(context_), active(active_) {
            if (active) {
                modules::beginSyncGroup();
            }
        }
        ~SyncGroup() {
            if (active) {
                modules::endSyncGroup(slots);
                addPendingSyncs(context, slots);
            }
        }
    } syncGroup(context, (providers[0]->meta->flags & modules::SCPI_COMMAND_FLAG_APPLY_ON_SYNC) != 0 || groupAdded);
    uint32_t powerChannels = 0;
    for (const auto &target : targets) {
        syncGroup.slots[target.slotIndex] = true;
        powerChannels |= getTargetPowerChannels(target);
    }

    // ends before the sync group: the outputs it switches off are in the same sync
    coupling::SplitRailsSwitch splitRailsSwitch(entry->pattern, powerChannels);

    for (size_t i = 0; i < targets.size(); i++) {
        const ScpiModuleProvider &provider = *providers[i];

        start.restore(context);

        std::vector<uint8_t> request;
        if (!encodeRequest(context, provider, targets[i], numberOverride, request)) {
            return SCPI_RES_ERR;
        }

        std::vector<uint8_t> response;
        uint64_t startTimeUs = DebugLogEnabled(debug_log::LEVEL_MODULE) ? debug_log::getTimeUs() : 0;
        auto result = transports[i]->transact(request, provider.meta->timeoutMs, response);
        if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
            debug_log::Record record(debug_log::LEVEL_MODULE, "module");
            if (result != ModuleScpiTransport::RESULT_OK) {
                record.severity("error");
            }
            record.slot(targets[i].slotIndex);
            record.str("type", "scpi");
            record.str("cmd", entry->pattern);
            record.str("result",
                result == ModuleScpiTransport::RESULT_OK ? "OK" :
                result == ModuleScpiTransport::RESULT_TIMEOUT ? "timeout" :
                result == ModuleScpiTransport::RESULT_TOO_LARGE ? "too large" :
                "not available");
            record.num("requestLength", request.size());
            record.num("responseLength", response.size());
            record.num("durationUs", debug_log::getTimeUs() - startTimeUs);
            record.write();
        }
        if (result != ModuleScpiTransport::RESULT_OK) {
            splitRailsSwitch.onSent(getTargetPowerChannels(targets[i]), false);
            if (result == ModuleScpiTransport::RESULT_TOO_LARGE) {
                SCPI_ErrorPush(context, SCPI_ERROR_TOO_MUCH_DATA);
            } else if (result == ModuleScpiTransport::RESULT_TIMEOUT) {
                modules::reportModuleError(targets[i].slotIndex, "SCPI: no response for %s", entry->pattern);
                SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_ERROR);
            } else {
                SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
            }
            return SCPI_RES_ERR;
        }

        bool isSucceeded = decodeResponse(context, provider, targets[i], response, numValues);
        if (!isSucceeded) {
            ok = false;
        }
        splitRailsSwitch.onSent(getTargetPowerChannels(targets[i]), isSucceeded);

        // BB3+ refreshes what it keeps from the module
        if (!(provider.meta->flags & modules::SCPI_COMMAND_FLAG_QUERY)) {
            modules::onCommandForwarded(targets[i].slotIndex);
        }
    }

    // A query always has a response: the line ending is written only after a
    // value, so a query without values (e.g. SYSTem:CHANnel:FUNCtion? of a
    // channel without resources) gets "", as the BB3+ queries (INSTrument:
    // CATalog?). Not an empty line: clients wait for a line with a value.
    if (ok && numValues == 0 && (providers[0]->meta->flags & modules::SCPI_COMMAND_FLAG_QUERY)) {
        SCPI_ResultText(context, "");
    }

    return ok ? SCPI_RES_OK : SCPI_RES_ERR;
}

} // namespace scpi
} // namespace eez
