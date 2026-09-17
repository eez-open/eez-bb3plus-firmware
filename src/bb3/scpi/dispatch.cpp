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
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include <bb3-module.h>

#include <eez/core/unit.h>

#include <bb3/tasks.h>
#include <bb3/debug_log.h>
#include <bb3/firmware.h>
#include <bb3/persist_conf.h>
#include <bb3/power_channels.h>
#include <bb3/scpi/scpi.h>
#include <bb3/scpi/params.h>
#include <bb3/module/module.h>
#include <bb3/module/module-scpi-client.h>
#include <bb3/scpi/registry.h>
#include <bb3/scpi/sequencing.h>

namespace eez {
namespace scpi {

using modules::ModuleScpiTransport;
using modules::ScpiCommandMetadata;
using modules::ScpiParamMetadata;
using modules::ScpiResponseItemMetadata;

namespace {

static const int MAX_SUFFIXES = 8;

// Part of the command that goes to one module: with channel list addressing
// the channel list is split into runs of consecutive channels in the same
// slot, so the results stay in the original order.
struct Target {
    int slotIndex;
    uint8_t localChannel;
    std::vector<uint8_t> channels; // channel list addressing only
    // channel list parameter not given, channels is the selected channel
    bool channelsFromSelection;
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

struct Writer {
    std::vector<uint8_t> &data;

    void bytes(const void *value, size_t length) {
        const uint8_t *p = (const uint8_t *)value;
        data.insert(data.end(), p, p + length);
    }
    void u8(uint8_t value) { data.push_back(value); }
    void u16(uint16_t value) { bytes(&value, sizeof(value)); }
    void u32(uint32_t value) { bytes(&value, sizeof(value)); }
    void i32(int32_t value) { bytes(&value, sizeof(value)); }
    void f64(double value) { bytes(&value, sizeof(value)); }
};

struct Reader {
    const uint8_t *p;
    const uint8_t *end;

    bool bytes(void *value, size_t length) {
        if ((size_t)(end - p) < length) {
            return false;
        }
        memcpy(value, p, length);
        p += length;
        return true;
    }
    bool skip(size_t length, const uint8_t *&data) {
        if ((size_t)(end - p) < length) {
            return false;
        }
        data = p;
        p += length;
        return true;
    }
};

////////////////////////////////////////////////////////////////////////////////

int getNumSuffixes(const char *pattern) {
    int n = 0;
    for (; *pattern; pattern++) {
        if (*pattern == '#') {
            n++;
        }
    }
    return n > MAX_SUFFIXES ? MAX_SUFFIXES : n;
}

// SCPI short/long form match, e.g. "MINimum" matches MIN and MINIMUM
bool matchMnemonic(const char *pattern, const char *str, size_t len) {
    size_t patternLen = strlen(pattern);
    size_t shortLen = 0;
    while (shortLen < patternLen && !islower((unsigned char)pattern[shortLen])) {
        shortLen++;
    }
    if (len != shortLen && len != patternLen) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (toupper((unsigned char)pattern[i]) != toupper((unsigned char)str[i])) {
            return false;
        }
    }
    return true;
}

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

Unit getUnit(uint16_t scpiUnit) {
    switch (scpiUnit) {
    case SCPI_UNIT_VOLT: return UNIT_VOLT;
    case SCPI_UNIT_AMPER: return UNIT_AMPER;
    case SCPI_UNIT_WATT: return UNIT_WATT;
    case SCPI_UNIT_SECOND: return UNIT_SECOND;
    case SCPI_UNIT_CELSIUS: return UNIT_CELSIUS;
    case SCPI_UNIT_OHM: return UNIT_OHM;
    case SCPI_UNIT_HERTZ: return UNIT_HERTZ;
    case SCPI_UNIT_JOULE: return UNIT_JOULE;
    case SCPI_UNIT_FARAD: return UNIT_FARAD;
    default: return UNIT_NONE;
    }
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
            targets.push_back(Target{ selectedChannel->slotIndex, BB3_SCPI_NO_CHANNEL, { selectedChannel->subchannelIndex }, true });
            return RESOLVE_OK;
        }

        // (@...) channel list or CHn power channel, as in the built-in commands
        ChannelList channelList;
        scpi::param_channels(context, &param, channelList);
        if (channelList.numChannels == 0) {
            if (!SCPI_ParamErrorOccurred(context)) {
                SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            }
            return RESOLVE_ERROR;
        }

        for (int i = 0; i < channelList.numChannels; i++) {
            const ChannelAddress &channelAddress = channelList.channels[i];
            if (targets.empty() || targets.back().slotIndex != channelAddress.slotIndex) {
                targets.push_back(Target{ channelAddress.slotIndex, BB3_SCPI_NO_CHANNEL, {}, false });
            }
            targets.back().channels.push_back(channelAddress.subchannelIndex);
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

            if (!scpi::absoluteChannelIndexToChannelAddress(channelNumber - 1, channelAddress)) {
                SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
                return RESOLVE_ERROR;
            }
        } else if (!scpi::getSelectedPowerChannel(context, channelAddress)) {
            return RESOLVE_NO_TARGET;
        }

        targets.push_back(Target{ channelAddress.slotIndex, channelAddress.subchannelIndex, {}, false });
        return RESOLVE_OK;
    }

    case BB3_SCPI_ADDRESSING_POWER_CHANNEL_SUFFIX: {
        int32_t numbers[MAX_SUFFIXES];
        int numSuffixes = getNumSuffixes(meta->pattern);
        SCPI_CommandNumbers(context, numbers, numSuffixes, 0);
        int32_t channelNumber = index < numSuffixes ? numbers[index] : 0;

        ChannelAddress channelAddress;
        if (channelNumber != 0) {
            if (!scpi::absoluteChannelIndexToChannelAddress(channelNumber - 1, channelAddress)) {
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

        targets.push_back(Target{ channelAddress.slotIndex, channelAddress.subchannelIndex, {}, false });
        return RESOLVE_OK;
    }

    case BB3_SCPI_ADDRESSING_SLOT_SUFFIX: {
        int32_t numbers[MAX_SUFFIXES];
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
        targets.push_back(Target{ channelAddress.slotIndex, channelAddress.subchannelIndex, {}, false });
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
    case BB3_SCPI_ADDRESSING_INTERNAL:
        // not in the command tree (registry.cpp)
        break;
    }

    return RESOLVE_NO_TARGET;
}

////////////////////////////////////////////////////////////////////////////////

bool hasWireType(const ScpiParamMetadata &paramMeta, bb3_scpi_wire_type_t wireType) {
    return (paramMeta.wireTypeMask & (1 << wireType)) != 0;
}

// Encodes the next parameter as wire type + value. present is false if
// there are no more parameters. Returns false on error (error is pushed).
bool encodeValue(scpi_t *context, const ScpiModuleProvider &provider, const ScpiParamMetadata &paramMeta,
    bool isAddressingChannelList, const Target &target, Writer &w, bool &present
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
            scpi::param_channels(context, &param, channelList);
            if (channelList.numChannels == 0) {
                if (!SCPI_ParamErrorOccurred(context)) {
                    SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
                }
                return false;
            }
            for (int i = 0; i < channelList.numChannels; i++) {
                if (channelList.channels[i].slotIndex != target.slotIndex) {
                    SCPI_ErrorPush(context, SCPI_ERROR_SETTINGS_CONFLICT);
                    return false;
                }
                channels.push_back(channelList.channels[i].subchannelIndex);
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

bool encodeRequest(scpi_t *context, const ScpiModuleProvider &provider, const Target &target, std::vector<uint8_t> &request) {
    const ScpiCommandMetadata *meta = provider.meta;
    bb3_scpi_addressing_t addressingKind = (bb3_scpi_addressing_t)meta->addressing.kind;
    int addressingIndex = meta->addressing.index;

    Writer w{ request };

    w.u16(provider.commandId);
    w.u8(target.localChannel);

    // header suffixes, except the one used for addressing
    int32_t numbers[MAX_SUFFIXES];
    int numSuffixes = getNumSuffixes(meta->pattern);
    SCPI_CommandNumbers(context, numbers, numSuffixes, 1);
    bool isAddressingSuffix =
        addressingKind == BB3_SCPI_ADDRESSING_POWER_CHANNEL_SUFFIX ||
        addressingKind == BB3_SCPI_ADDRESSING_SLOT_SUFFIX;
    w.u8((uint8_t)(isAddressingSuffix && addressingIndex < numSuffixes ? numSuffixes - 1 : numSuffixes));
    for (int i = 0; i < numSuffixes; i++) {
        if (!(isAddressingSuffix && i == addressingIndex)) {
            w.i32(numbers[i]);
        }
    }

    uint32_t numParams = meta->params.count;
    w.u8((uint8_t)numParams);

    for (uint32_t i = 0; i < numParams; i++) {
        const ScpiParamMetadata &paramMeta = *meta->params[i];
        bool isOptional = (paramMeta.flags & modules::SCPI_PARAM_FLAG_OPTIONAL) != 0;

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
            if (!scpi::checkPassword(context, persist_conf::devConf.calibrationPassword)) {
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

// the power channel of the target (its errors are of CH1, see
// power_channels::toChannelError), -1 if none
int getTargetPowerChannelIndex(const Target &target) {
    int subchannelIndex = target.localChannel != BB3_SCPI_NO_CHANNEL ? target.localChannel : !target.channels.empty() ? target.channels[0] : -1;
    return subchannelIndex != -1 ? power_channels::getPowerChannelIndex(ChannelAddress(target.slotIndex, subchannelIndex)) : -1;
}

// Pushes the module errors and writes the results. Returns false if there
// was an error.
bool decodeResponse(scpi_t *context, const ScpiModuleProvider &provider, const Target &target, const std::vector<uint8_t> &response) {
    const ScpiCommandMetadata *meta = provider.meta;

    Reader r{ response.data(), response.data() + response.size() };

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
        SCPI_ErrorPush(context, (int16_t)power_channels::toChannelError(error, getTargetPowerChannelIndex(target)));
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
                Unit unit = itemMeta ? getUnit(itemMeta->unit) : UNIT_NONE;
                if (unit != UNIT_NONE) {
                    scpi::result_float(context, (float)value, unit);
                } else {
                    SCPI_ResultDouble(context, value);
                }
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
                    scpi::resultChoiceName(context, (scpi_choice_def_t *)provider.module->getEnumChoices(itemMeta->enumIndex), value);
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
    }

    return numErrors == 0;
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

    // all the targets must be modules that define this command, or none
    std::vector<const ScpiModuleProvider *> providers;
    std::vector<ModuleScpiTransport *> transports;
    for (const auto &target : targets) {
        const ScpiModuleProvider *provider = entry->findModuleProvider(target.slotIndex);
        ModuleScpiTransport *transport = provider ? modules::getScpiTransport(target.slotIndex) : nullptr;
        if (provider && transport) {
            providers.push_back(provider);
            transports.push_back(transport);
        }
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

    bool ok = true;

    // the command is applied by all the target modules at the same time, on
    // the sync sent after it
    struct SyncGroup {
        bool active;
        bool slots[NUM_SLOTS] = {};
        explicit SyncGroup(bool active_) : active(active_) {
            if (active) {
                modules::beginSyncGroup();
            }
        }
        ~SyncGroup() {
            if (active) {
                modules::endSyncGroup(slots);
            }
        }
    } syncGroup((providers[0]->meta->flags & modules::SCPI_COMMAND_FLAG_APPLY_ON_SYNC) != 0);
    for (const auto &target : targets) {
        syncGroup.slots[target.slotIndex] = true;
    }

    for (size_t i = 0; i < targets.size(); i++) {
        const ScpiModuleProvider &provider = *providers[i];

        start.restore(context);

        std::vector<uint8_t> request;
        if (!encodeRequest(context, provider, targets[i], request)) {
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

        if (!decodeResponse(context, provider, targets[i], response)) {
            ok = false;
        }

        // BB3+ refreshes what it keeps from the module
        if (!(provider.meta->flags & modules::SCPI_COMMAND_FLAG_QUERY)) {
            modules::onCommandForwarded(targets[i].slotIndex);
        }
    }

    return ok ? SCPI_RES_OK : SCPI_RES_ERR;
}

} // namespace scpi
} // namespace eez
