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

#include <ctype.h>
#include <math.h>
#include <stdio.h>

#include <atomic>
#include <mutex>
#include <unordered_map>

#include <eez/conf-internal.h>

#include <scpi/scpi.h>

#include <bb3-protocol.h>

#include <bb3/tasks.h>
#include <bb3/debug_log.h>
#include <bb3/power_channels.h>
#include <bb3/coupling/coupling.h>
#include <bb3/tracking/tracking.h>

#include "module.h"
#include "module-comm.h"
#include "module-scpi-client.h"
#include "module-scpi-wire.h"

// libscpi, utils_private.h
extern "C" scpi_bool_t matchCommand(const char *pattern, const char *cmd, size_t len, int32_t *numbers, size_t numbers_len, int32_t default_value);

namespace eez {
namespace modules {

////////////////////////////////////////////////////////////////////////////////

bool ScpiResult::getNumber(size_t index, float &value) const {
    if (index >= items.size()) {
        return false;
    }
    const Item &item = items[index];
    if (item.type != BB3_SCPI_WIRE_TYPE_NUMBER && item.type != BB3_SCPI_WIRE_TYPE_INT32) {
        return false;
    }
    value = (float)item.number;
    return true;
}

bool ScpiResult::getInt(size_t index, int &value) const {
    if (index >= items.size()) {
        return false;
    }
    const Item &item = items[index];
    if (
        item.type != BB3_SCPI_WIRE_TYPE_INT32 &&
        item.type != BB3_SCPI_WIRE_TYPE_NUMBER &&
        item.type != BB3_SCPI_WIRE_TYPE_BOOL &&
        item.type != BB3_SCPI_WIRE_TYPE_CHOICE
    ) {
        return false;
    }
    value = (int)lround(item.number);
    return true;
}

bool ScpiResult::getBool(size_t index, bool &value) const {
    int intValue;
    if (!getInt(index, intValue)) {
        return false;
    }
    value = intValue != 0;
    return true;
}

bool ScpiResult::getChoice(size_t index, const char *const *mnemonics, int count, int &value) const {
    if (index >= items.size() || items[index].type != BB3_SCPI_WIRE_TYPE_CHOICE) {
        return false;
    }
    const std::string &name = items[index].text;
    for (int i = 0; i < count; i++) {
        if (matchMnemonic(name.c_str(), mnemonics[i], strlen(mnemonics[i]))) {
            value = i;
            return true;
        }
    }
    return false;
}

bool ScpiResult::getText(size_t index, std::string &text) const {
    if (index >= items.size()) {
        return false;
    }
    const Item &item = items[index];
    if (item.type != BB3_SCPI_WIRE_TYPE_STRING && item.type != BB3_SCPI_WIRE_TYPE_RAW && item.type != BB3_SCPI_WIRE_TYPE_BLOCK) {
        return false;
    }
    text = item.text;
    return true;
}

////////////////////////////////////////////////////////////////////////////////

namespace {

// Command ids of the headers already looked up, per slot. The metadata is
// the module's for as long as the module is in the slot.
struct CommandIds {
    const Metadata *metadata = nullptr;
    std::unordered_map<std::string, int> ids;
};

std::mutex g_commandIdsMutex;
CommandIds g_commandIds[NUM_SLOTS];

std::atomic<uint32_t> g_forwardedCommandCount[NUM_SLOTS];

const Metadata *getSlotMetadata(int slotIndex) {
    Module *module = getModule(slotIndex);
    return module ? module->getMetadata() : nullptr;
}

// index of the command in the metadata, -1 if the module doesn't have it
int findCommand(const Metadata *metadata, const char *header) {
    size_t headerLength = strlen(header);
    int32_t numbers[BB3_SCPI_MAX_SUFFIXES];
    for (uint32_t i = 0; i < metadata->scpiCommands.count; i++) {
        const char *pattern = (const char *)metadata->scpiCommands[i]->pattern;
        if (pattern && *pattern && matchCommand(pattern, header, headerLength, numbers, BB3_SCPI_MAX_SUFFIXES, 1)) {
            return (int)i;
        }
    }
    return -1;
}

// index of the command in the module metadata, -1 if the module doesn't have it
int findCommand(int slotIndex, const char *header) {
    const Metadata *metadata = getSlotMetadata(slotIndex);
    if (!metadata) {
        return -1;
    }

    std::lock_guard<std::mutex> lock(g_commandIdsMutex);

    CommandIds &commandIds = g_commandIds[slotIndex];
    if (commandIds.metadata != metadata) {
        commandIds.metadata = metadata;
        commandIds.ids.clear();
    }

    auto it = commandIds.ids.find(header);
    if (it != commandIds.ids.end()) {
        return it->second;
    }

    int commandId = findCommand(metadata, header);
    commandIds.ids[header] = commandId;
    return commandId;
}

// Writes the argument as the parameter type (wire type + value), 0 or the
// SCPI error.
int encodeArg(const Metadata *metadata, const ScpiParamMetadata &paramMeta, const ScpiArg &arg, ScpiWireWriter &w) {
    uint16_t mask = paramMeta.wireTypeMask;

    switch (arg.kind) {
    case ScpiArg::KIND_NUMBER:
        if (hasWireType(mask, BB3_SCPI_WIRE_TYPE_NUMBER)) {
            w.u8(BB3_SCPI_WIRE_TYPE_NUMBER);
            w.u8(BB3_SCPI_NUMBER_VALUE);
            w.f64(arg.number);
        } else if (hasWireType(mask, BB3_SCPI_WIRE_TYPE_INT32)) {
            w.u8(BB3_SCPI_WIRE_TYPE_INT32);
            w.i32((int32_t)lround(arg.number));
        } else if (hasWireType(mask, BB3_SCPI_WIRE_TYPE_BOOL)) {
            w.u8(BB3_SCPI_WIRE_TYPE_BOOL);
            w.u8(arg.number != 0 ? 1 : 0);
        } else if (hasWireType(mask, BB3_SCPI_WIRE_TYPE_CHOICE)) {
            w.u8(BB3_SCPI_WIRE_TYPE_CHOICE);
            w.i32((int32_t)lround(arg.number));
        } else {
            return SCPI_ERROR_DATA_TYPE_ERROR;
        }
        return 0;

    case ScpiArg::KIND_SPECIAL:
        if (!hasWireType(mask, BB3_SCPI_WIRE_TYPE_NUMBER) || !(paramMeta.specialMask & (1 << arg.special))) {
            return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
        }
        w.u8(BB3_SCPI_WIRE_TYPE_NUMBER);
        w.u8((uint8_t)arg.special);
        w.f64(0);
        return 0;

    case ScpiArg::KIND_TEXT:
        if (hasWireType(mask, BB3_SCPI_WIRE_TYPE_CHOICE) && paramMeta.enumIndex < metadata->scpiEnums.count) {
            const ScpiEnumMetadata *scpiEnum = metadata->scpiEnums[paramMeta.enumIndex];
            for (uint32_t i = 0; i < scpiEnum->members.count; i++) {
                const ScpiEnumMemberMetadata *member = scpiEnum->members[i];
                if (matchMnemonic((const char *)member->name, (const char *)arg.data, arg.length)) {
                    w.u8(BB3_SCPI_WIRE_TYPE_CHOICE);
                    w.i32(member->value);
                    return 0;
                }
            }
            if (!hasWireType(mask, BB3_SCPI_WIRE_TYPE_STRING)) {
                return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
            }
        }
        if (hasWireType(mask, BB3_SCPI_WIRE_TYPE_STRING) || hasWireType(mask, BB3_SCPI_WIRE_TYPE_RAW)) {
            if (arg.length > 0xFFFF) {
                return SCPI_ERROR_TOO_MUCH_DATA;
            }
            w.u8(hasWireType(mask, BB3_SCPI_WIRE_TYPE_STRING) ? BB3_SCPI_WIRE_TYPE_STRING : BB3_SCPI_WIRE_TYPE_RAW);
            w.u16((uint16_t)arg.length);
            w.bytes(arg.data, arg.length);
            return 0;
        }
        return SCPI_ERROR_DATA_TYPE_ERROR;

    case ScpiArg::KIND_BLOCK:
        if (!hasWireType(mask, BB3_SCPI_WIRE_TYPE_BLOCK)) {
            return SCPI_ERROR_DATA_TYPE_ERROR;
        }
        w.u8(BB3_SCPI_WIRE_TYPE_BLOCK);
        w.u32(arg.length);
        w.bytes(arg.data, arg.length);
        return 0;
    }

    return SCPI_ERROR_DATA_TYPE_ERROR;
}

// Request body (see BB3_RECORD_TAG_SCPI_REQUEST): the channel goes where the
// addressing of the command expects it, the arguments are the other
// parameters in order. Returns 0 or the SCPI error.
int encodeRequest(const Metadata *metadata, uint16_t commandId, const char *header, int channelIndex, ScpiArgs args, std::vector<uint8_t> &request) {
    const ScpiCommandMetadata *meta = metadata->scpiCommands[commandId];
    bb3_scpi_addressing_t addressingKind = (bb3_scpi_addressing_t)meta->addressing.kind;
    int addressingIndex = meta->addressing.index;

    bool channelInLocalChannel =
        addressingKind == BB3_SCPI_ADDRESSING_POWER_CHANNEL_PARAM ||
        addressingKind == BB3_SCPI_ADDRESSING_POWER_CHANNEL_SUFFIX ||
        addressingKind == BB3_SCPI_ADDRESSING_SELECTED;

    ScpiWireWriter w{ request };

    w.u16(commandId);
    w.u8(channelInLocalChannel && channelIndex >= 0 ? (uint8_t)channelIndex : BB3_SCPI_NO_CHANNEL);

    // header suffixes from the header text, except the one used for the
    // addressing
    int32_t numbers[BB3_SCPI_MAX_SUFFIXES];
    int numSuffixes = getNumSuffixes((const char *)meta->pattern);
    matchCommand((const char *)meta->pattern, header, strlen(header), numbers, BB3_SCPI_MAX_SUFFIXES, 1);
    bool isAddressingSuffix =
        addressingKind == BB3_SCPI_ADDRESSING_POWER_CHANNEL_SUFFIX ||
        addressingKind == BB3_SCPI_ADDRESSING_SLOT_SUFFIX;
    w.u8((uint8_t)(isAddressingSuffix && addressingIndex < numSuffixes ? numSuffixes - 1 : numSuffixes));
    for (int i = 0; i < numSuffixes; i++) {
        if (!(isAddressingSuffix && i == addressingIndex)) {
            w.i32(numbers[i]);
        }
    }

    const ScpiArg *arg = args.begin();

    uint32_t numParams = meta->params.count;
    w.u8((uint8_t)numParams);

    for (uint32_t i = 0; i < numParams; i++) {
        const ScpiParamMetadata &paramMeta = *meta->params[i];

        if (addressingKind == BB3_SCPI_ADDRESSING_POWER_CHANNEL_PARAM && (int)i == addressingIndex) {
            // the channel is in local_channel
            w.u8(BB3_SCPI_WIRE_TYPE_NONE);
            continue;
        }

        if (paramMeta.flags & SCPI_PARAM_FLAG_CALIBRATION_PASSWORD) {
            // checked by BB3+, BB3+ itself doesn't need it
            w.u8(BB3_SCPI_WIRE_TYPE_NONE);
            continue;
        }

        if (addressingKind == BB3_SCPI_ADDRESSING_CHANNEL_LIST_PARAM && (int)i == addressingIndex) {
            if (channelIndex < 0) {
                return SCPI_ERROR_HARDWARE_MISSING;
            }
            w.u8(BB3_SCPI_WIRE_TYPE_CHANNEL_LIST);
            w.u8(1);
            w.u8((uint8_t)channelIndex);
            continue;
        }

        if (paramMeta.flags & SCPI_PARAM_FLAG_LIST) {
            // all the remaining arguments
            if (arg == args.end()) {
                if (!(paramMeta.flags & SCPI_PARAM_FLAG_OPTIONAL)) {
                    return SCPI_ERROR_MISSING_PARAMETER;
                }
                w.u8(BB3_SCPI_WIRE_TYPE_NONE);
                continue;
            }
            w.u8(BB3_SCPI_WIRE_TYPE_LIST);
            w.u16((uint16_t)(args.end() - arg));
            for (; arg != args.end(); arg++) {
                int err = encodeArg(metadata, paramMeta, *arg, w);
                if (err) {
                    return err;
                }
            }
            continue;
        }

        if (arg == args.end()) {
            if (!(paramMeta.flags & SCPI_PARAM_FLAG_OPTIONAL)) {
                return SCPI_ERROR_MISSING_PARAMETER;
            }
            w.u8(BB3_SCPI_WIRE_TYPE_NONE);
            continue;
        }

        int err = encodeArg(metadata, paramMeta, *arg++, w);
        if (err) {
            return err;
        }
    }

    if (arg != args.end()) {
        return SCPI_ERROR_PARAMETER_NOT_ALLOWED;
    }

    return 0;
}

// name of the enum member with the value, from the response item metadata,
// nullptr if none
const char *getChoiceName(const Metadata *metadata, const ScpiCommandMetadata *meta, size_t itemIndex, int32_t value) {
    if (!metadata || !meta || meta->response.count == 0) {
        return nullptr;
    }
    // the last response item can be a list, it is used for the rest
    const ScpiResponseItemMetadata *itemMeta = meta->response[itemIndex < meta->response.count ? (uint32_t)itemIndex : meta->response.count - 1];
    if (itemMeta->enumIndex >= metadata->scpiEnums.count) {
        return nullptr;
    }
    const ScpiEnumMetadata *scpiEnum = metadata->scpiEnums[itemMeta->enumIndex];
    for (uint32_t i = 0; i < scpiEnum->members.count; i++) {
        if (scpiEnum->members[i]->value == value) {
            return (const char *)scpiEnum->members[i]->name;
        }
    }
    return nullptr;
}

// Response body: the first module error or the items (a choice gets the name
// of its enum member in the text, no metadata for a runtime command). Returns
// 0 or the SCPI error.
int decodeResponse(const Metadata *metadata, const ScpiCommandMetadata *meta, const std::vector<uint8_t> &response, ScpiResult *result) {
    ScpiWireReader r{ response.data(), response.data() + response.size() };

    uint8_t numErrors;
    if (!r.bytes(&numErrors, sizeof(numErrors))) {
        return SCPI_ERROR_HARDWARE_ERROR;
    }
    int firstError = 0;
    for (uint8_t i = 0; i < numErrors; i++) {
        int16_t error;
        if (!r.bytes(&error, sizeof(error))) {
            return SCPI_ERROR_HARDWARE_ERROR;
        }
        if (i == 0) {
            firstError = error;
        }
    }
    if (firstError) {
        return firstError;
    }

    uint16_t numItems;
    if (!r.bytes(&numItems, sizeof(numItems))) {
        return SCPI_ERROR_HARDWARE_ERROR;
    }

    for (uint16_t i = 0; i < numItems; i++) {
        ScpiResult::Item item;
        item.special = BB3_SCPI_NUMBER_VALUE;
        item.number = 0;

        uint8_t type;
        if (!r.bytes(&type, sizeof(type))) {
            return SCPI_ERROR_HARDWARE_ERROR;
        }
        item.type = (bb3_scpi_wire_type_t)type;

        bool ok = true;
        switch (item.type) {
        case BB3_SCPI_WIRE_TYPE_INT32:
        case BB3_SCPI_WIRE_TYPE_CHOICE: {
            int32_t value = 0;
            ok = r.bytes(&value, sizeof(value));
            item.number = value;
            if (ok && item.type == BB3_SCPI_WIRE_TYPE_CHOICE) {
                const char *name = getChoiceName(metadata, meta, i, value);
                if (name) {
                    item.text = name;
                }
            }
            break;
        }
        case BB3_SCPI_WIRE_TYPE_NUMBER: {
            uint8_t special = 0;
            ok = r.bytes(&special, sizeof(special)) && r.bytes(&item.number, sizeof(item.number));
            item.special = (bb3_scpi_special_number_t)special;
            break;
        }
        case BB3_SCPI_WIRE_TYPE_BOOL: {
            uint8_t value = 0;
            ok = r.bytes(&value, sizeof(value));
            item.number = value ? 1 : 0;
            break;
        }
        case BB3_SCPI_WIRE_TYPE_STRING:
        case BB3_SCPI_WIRE_TYPE_RAW: {
            uint16_t length = 0;
            ok = r.bytes(&length, sizeof(length)) && (size_t)(r.end - r.p) >= length;
            if (ok) {
                item.text.assign((const char *)r.p, length);
                r.p += length;
            }
            break;
        }
        case BB3_SCPI_WIRE_TYPE_BLOCK: {
            uint32_t length = 0;
            ok = r.bytes(&length, sizeof(length)) && (size_t)(r.end - r.p) >= length;
            if (ok) {
                item.text.assign((const char *)r.p, length);
                r.p += length;
            }
            break;
        }
        default:
            ok = false;
            break;
        }

        if (!ok) {
            return SCPI_ERROR_HARDWARE_ERROR;
        }

        if (result) {
            result->items.push_back(std::move(item));
        }
    }

    return 0;
}

struct RuntimeCommandInfo {
    const char *header; // for the debug log
    bool applyOnSync;
};

const uint32_t RUNTIME_COMMAND_TIMEOUT_MS = 1000;

// nullptr if it is not a runtime command
const RuntimeCommandInfo *getRuntimeCommandInfo(bb3_runtime_command_t runtimeCommand) {
    static const RuntimeCommandInfo infos[] = {
        { "SYST:CHAN:CAT?", false }, // BB3_RUNTIME_COMMAND_CHANNEL_CATALOG
        { "SYST:SNO?", false },      // BB3_RUNTIME_COMMAND_SNO
        { "*STB?", false },          // BB3_RUNTIME_COMMAND_STB
        { "STAT:INST:ISUM?", false },// BB3_RUNTIME_COMMAND_ISUMMARY
        { "SYST:EVEN?", false },     // BB3_RUNTIME_COMMAND_EVENT_NEXT
        { "INIT", false },           // BB3_RUNTIME_COMMAND_INITIATE
        { "*TRG", true },            // BB3_RUNTIME_COMMAND_TRG
        { "ABOR", false },           // BB3_RUNTIME_COMMAND_ABORT
        { "TRIG:STAT?", false },     // BB3_RUNTIME_COMMAND_TRIGGER_STATE
        { "*RST", false },           // BB3_RUNTIME_COMMAND_RST
    };
    static_assert(sizeof(infos) / sizeof(infos[0]) == BB3_RUNTIME_COMMAND_RST - BB3_RUNTIME_COMMAND_FIRST + 1, "a runtime command without info");
    unsigned index = (unsigned)runtimeCommand - BB3_RUNTIME_COMMAND_FIRST;
    return index < sizeof(infos) / sizeof(infos[0]) ? &infos[index] : nullptr;
}

// Request body of a runtime command: no channel, suffixes or parameters.
void encodeRuntimeRequest(bb3_runtime_command_t runtimeCommand, std::vector<uint8_t> &request) {
    ScpiWireWriter w{ request };
    w.u16((uint16_t)runtimeCommand);
    w.u8(BB3_SCPI_NO_CHANNEL);
    w.u8(0); // suffixes
    w.u8(0); // parameters
}

} // namespace

////////////////////////////////////////////////////////////////////////////////

ScpiClient::ScpiClient(int slotIndex_, int channelIndex_)
    : slotIndex(slotIndex_), channelIndex(channelIndex_)
{
}

ScpiClient::ScpiClient(ChannelAddress channelAddress)
    : slotIndex(channelAddress.slotIndex), channelIndex(channelAddress.channelIndex)
{
}

bool ScpiClient::has(const char *header) const {
    return findCommand(slotIndex, header) != -1 && getScpiTransport(slotIndex) != nullptr;
}

int ScpiClient::command(const char *header, std::initializer_list<ScpiArg> args) const {
    return execute(header, ScpiArgs(args.begin(), args.size()), nullptr);
}

// nullptr if the module in the slot doesn't have the command
static const ScpiCommandMetadata *getCommandMetadata(int slotIndex, const char *header) {
    int commandId = findCommand(slotIndex, header);
    return commandId != -1 ? getSlotMetadata(slotIndex)->scpiCommands[commandId] : nullptr;
}

// The parameter of the command that takes the first argument (the channel
// and the calibration password are not arguments), nullptr if none.
static const ScpiParamMetadata *getFirstArgParam(const ScpiCommandMetadata *meta) {
    bb3_scpi_addressing_t addressingKind = (bb3_scpi_addressing_t)meta->addressing.kind;
    bool hasAddressingParam =
        addressingKind == BB3_SCPI_ADDRESSING_POWER_CHANNEL_PARAM ||
        addressingKind == BB3_SCPI_ADDRESSING_CHANNEL_LIST_PARAM;
    for (uint32_t i = 0; i < meta->params.count; i++) {
        const ScpiParamMetadata *paramMeta = meta->params[i];
        if ((hasAddressingParam && (int)i == meta->addressing.index) || (paramMeta->flags & SCPI_PARAM_FLAG_CALIBRATION_PASSWORD)) {
            continue;
        }
        return paramMeta;
    }
    return nullptr;
}

// The number argument (the first argument) of a command for the channels of a
// tracking group of different module types, as checkTrackingRange in
// bb3/scpi/dispatch.cpp: checked against the range of every channel (the query
// of the command with MIN and MAX) before anything is sent, MIN and MAX are
// replaced by the highest MIN and the lowest MAX of the group. A channel whose
// module can't tell its range is not checked. Returns 0 or
// SCPI_ERROR_DATA_OUT_OF_RANGE.
static int checkGroupRange(const char *header, const std::vector<ChannelAddress> &targets, std::vector<ScpiArg> &args) {
    bool differentTypes = false;
    for (const ChannelAddress &target : targets) {
        if (getSlotMetadata(target.slotIndex)->moduleType != getSlotMetadata(targets[0].slotIndex)->moduleType) {
            differentTypes = true;
        }
    }
    if (!differentTypes || args.empty()) {
        return 0;
    }

    ScpiArg &arg = args[0];
    bool isLimit = arg.kind == ScpiArg::KIND_SPECIAL && (arg.special == BB3_SCPI_NUMBER_MIN || arg.special == BB3_SCPI_NUMBER_MAX);
    if (arg.kind != ScpiArg::KIND_NUMBER && !isLimit) {
        // DEF, a text, ...: each channel by itself
        return 0;
    }
    int commandId = findCommand(targets[0].slotIndex, header);
    const ScpiParamMetadata *paramMeta = commandId != -1 ? getFirstArgParam(getSlotMetadata(targets[0].slotIndex)->scpiCommands[commandId]) : nullptr;
    if (!paramMeta || !hasWireType(paramMeta->wireTypeMask, BB3_SCPI_WIRE_TYPE_NUMBER)) {
        // e.g. a boolean
        return 0;
    }

    std::string query = std::string(header) + "?";
    double low = -INFINITY;
    double high = INFINITY;
    for (const ChannelAddress &target : targets) {
        ScpiClient scpi(target);
        float min;
        float max;
        if (!scpi.queryNumber(query.c_str(), { BB3_SCPI_NUMBER_MIN }, min) && !scpi.queryNumber(query.c_str(), { BB3_SCPI_NUMBER_MAX }, max)) {
            if (min > low) {
                low = min;
            }
            if (max < high) {
                high = max;
            }
        }
    }

    if (isLimit) {
        double limit = arg.special == BB3_SCPI_NUMBER_MIN ? low : high;
        if (isfinite(limit)) {
            arg = ScpiArg(limit);
        }
        return 0;
    }

    double tolerance = 1E-6 * (isfinite(high) && fabs(high) > 1 ? fabs(high) : 1);
    if (arg.number < low - tolerance || arg.number > high + tolerance) {
        return SCPI_ERROR_DATA_OUT_OF_RANGE;
    }
    return 0;
}

int ScpiClient::userCommand(const char *header, std::initializer_list<ScpiArg> args, int *errorPowerChannelIndex) const {
    const ScpiCommandMetadata *meta = getCommandMetadata(slotIndex, header);
    if (!meta) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }
    uint16_t flags = meta->flags;

    int err = coupling::checkCommand(slotIndex, flags);
    if (err) {
        return err;
    }

    int powerChannelIndex = channelIndex >= 0 ? power_channels::getPowerChannelIndex(ChannelAddress(slotIndex, channelIndex)) : -1;
    if ((flags & SCPI_COMMAND_FLAG_QUERY) || powerChannelIndex < 0) {
        return command(header, args);
    }
    if ((flags & SCPI_COMMAND_FLAG_TRACKING_REFUSED) && tracking::isTracked(powerChannelIndex)) {
        return SCPI_ERROR_EXECUTE_ERROR_IN_TRACKING_MODE;
    }

    // both split rails, the tracking group
    const char *pattern = (const char *)meta->pattern;
    uint32_t powerChannels = coupling::addSplitRailsChannels(pattern, 1u << powerChannelIndex);
    if ((flags & SCPI_COMMAND_FLAG_TRACKING_GROUP) && (powerChannels & tracking::getGroup())) {
        powerChannels = coupling::addSplitRailsChannels(pattern, powerChannels | tracking::getGroup());
    }
    if (powerChannels == 1u << powerChannelIndex) {
        return command(header, args);
    }

    // this channel first, then the other channels whose module has it as a
    // group command
    std::vector<ChannelAddress> targets{ ChannelAddress(slotIndex, channelIndex) };
    for (int i = 0; i < CH_NUM; i++) {
        if (i == powerChannelIndex || !(powerChannels & (1u << i))) {
            continue;
        }
        ChannelAddress channelAddress = power_channels::getChannelAddress(i);
        const ScpiCommandMetadata *otherMeta = getCommandMetadata(channelAddress.slotIndex, header);
        if (otherMeta && (otherMeta->flags & SCPI_COMMAND_FLAG_TRACKING_GROUP)) {
            targets.push_back(channelAddress);
        }
    }

    std::vector<ScpiArg> groupArgs(args);
    err = checkGroupRange(header, targets, groupArgs);
    if (err) {
        return err;
    }

    coupling::SplitRailsSwitch splitRailsSwitch(pattern, powerChannels);

    for (size_t i = 0; i < targets.size(); i++) {
        int targetErr = ScpiClient(targets[i]).execute(header, groupArgs, nullptr);
        int targetPowerChannelIndex = power_channels::getPowerChannelIndex(targets[i]);
        splitRailsSwitch.onSent(1u << targetPowerChannelIndex, !targetErr);
        if (targetErr && !err && errorPowerChannelIndex) {
            *errorPowerChannelIndex = targetPowerChannelIndex;
        }
        if (targetErr && i == 0) {
            return targetErr;
        }
        if (targetErr && !err) {
            err = targetErr;
        }
    }
    return err;
}

int ScpiClient::query(const char *header, std::initializer_list<ScpiArg> args, ScpiResult &result) const {
    result.items.clear();
    return execute(header, ScpiArgs(args.begin(), args.size()), &result);
}

int ScpiClient::queryNumber(const char *header, std::initializer_list<ScpiArg> args, float &value) const {
    ScpiResult result;
    int err = query(header, args, result);
    if (err) {
        return err;
    }
    return result.getNumber(0, value) ? 0 : SCPI_ERROR_HARDWARE_ERROR;
}

int ScpiClient::queryInt(const char *header, std::initializer_list<ScpiArg> args, int &value) const {
    ScpiResult result;
    int err = query(header, args, result);
    if (err) {
        return err;
    }
    return result.getInt(0, value) ? 0 : SCPI_ERROR_HARDWARE_ERROR;
}

int ScpiClient::command(bb3_runtime_command_t runtimeCommand) const {
    return execute(runtimeCommand, nullptr);
}

int ScpiClient::query(bb3_runtime_command_t runtimeCommand, ScpiResult &result) const {
    result.items.clear();
    return execute(runtimeCommand, &result);
}

int ScpiClient::queryInt(bb3_runtime_command_t runtimeCommand, int &value) const {
    ScpiResult result;
    int err = query(runtimeCommand, result);
    if (err) {
        return err;
    }
    return result.getInt(0, value) ? 0 : SCPI_ERROR_HARDWARE_ERROR;
}

int ScpiClient::execute(const char *header, ScpiArgs args, ScpiResult *result) const {
    if (isControlThread()) {
        // the control thread exchanges the frames, it can't wait for the response
        modules::reportModuleError(slotIndex, "ScpiClient: %s called from the control thread", header);
        return SCPI_ERROR_EXECUTION_ERROR;
    }

    int commandId = findCommand(slotIndex, header);
    if (commandId == -1) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }

    const Metadata *metadata = getSlotMetadata(slotIndex);
    const ScpiCommandMetadata *meta = metadata->scpiCommands[commandId];

    std::vector<uint8_t> request;
    int err = encodeRequest(metadata, (uint16_t)commandId, header, channelIndex, args, request);
    if (err) {
        return err;
    }

    return transact(header, request, meta->timeoutMs, (meta->flags & SCPI_COMMAND_FLAG_APPLY_ON_SYNC) != 0, meta, result);
}

int ScpiClient::execute(bb3_runtime_command_t runtimeCommand, ScpiResult *result) const {
    const RuntimeCommandInfo *info = getRuntimeCommandInfo(runtimeCommand);
    if (!info) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }

    if (isControlThread()) {
        modules::reportModuleError(slotIndex, "ScpiClient: %s called from the control thread", info->header);
        return SCPI_ERROR_EXECUTION_ERROR;
    }

    std::vector<uint8_t> request;
    encodeRuntimeRequest(runtimeCommand, request);

    return transact(info->header, request, RUNTIME_COMMAND_TIMEOUT_MS, info->applyOnSync, nullptr, result);
}

int ScpiClient::transact(const char *header, const std::vector<uint8_t> &request, uint32_t timeoutMs, bool applyOnSync, const ScpiCommandMetadata *meta, ScpiResult *result) const {
    ModuleScpiTransport *transport = getScpiTransport(slotIndex);
    if (!transport) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }

    // the target module applies the command on the sync sent after it,
    // together with the other commands sent while a group is open
    if (applyOnSync) {
        beginSyncGroup();
    }

    uint64_t startTimeUs = DebugLogEnabled(debug_log::LEVEL_MODULE) ? debug_log::getTimeUs() : 0;

    std::vector<uint8_t> response;
    auto transactResult = transport->transact(request, timeoutMs, response);

    if (applyOnSync) {
        bool slots[NUM_SLOTS] = {};
        slots[slotIndex] = true;
        endSyncGroup(slots);
    }

    int err;
    if (transactResult == ModuleScpiTransport::RESULT_OK) {
        err = decodeResponse(meta ? getSlotMetadata(slotIndex) : nullptr, meta, response, result);
    } else if (transactResult == ModuleScpiTransport::RESULT_TOO_LARGE) {
        err = SCPI_ERROR_TOO_MUCH_DATA;
    } else if (transactResult == ModuleScpiTransport::RESULT_TIMEOUT) {
        modules::reportModuleError(slotIndex, "ScpiClient: no response for %s", header);
        err = SCPI_ERROR_HARDWARE_ERROR;
    } else {
        err = SCPI_ERROR_HARDWARE_MISSING;
    }

    if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
        debug_log::Record record(debug_log::LEVEL_MODULE, "module");
        if (err) {
            record.severity("error");
        }
        record.slot(slotIndex);
        record.str("type", "scpi-client");
        record.str("cmd", header);
        if (channelIndex >= 0 && meta) {
            record.num("ch", channelIndex);
        }
        record.num("err", err);
        record.num("durationUs", debug_log::getTimeUs() - startTimeUs);
        record.write();
    }

    return err;
}

////////////////////////////////////////////////////////////////////////////////

int queryAtBoot(ModuleComm &comm, bb3_runtime_command_t runtimeCommand, ScpiResult &result) {
    if (!getRuntimeCommandInfo(runtimeCommand)) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }

    std::vector<uint8_t> request;
    encodeRuntimeRequest(runtimeCommand, request);

    std::vector<uint8_t> response;
    if (!comm.transactScpiBlocking(request, response, RUNTIME_COMMAND_TIMEOUT_MS)) {
        return SCPI_ERROR_HARDWARE_ERROR;
    }

    result.items.clear();
    return decodeResponse(nullptr, nullptr, response, &result);
}

void onCommandForwarded(int slotIndex) {
    if (slotIndex >= 0 && slotIndex < NUM_SLOTS) {
        g_forwardedCommandCount[slotIndex]++;
    }
}

uint32_t getForwardedCommandCount(int slotIndex) {
    return slotIndex >= 0 && slotIndex < NUM_SLOTS ? g_forwardedCommandCount[slotIndex].load() : 0;
}

void forgetCommands(int slotIndex) {
    std::lock_guard<std::mutex> lock(g_commandIdsMutex);
    g_commandIds[slotIndex] = {};
}

} // namespace modules
} // namespace eez
