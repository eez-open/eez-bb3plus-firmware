/*
 * Copyright (C) 2026-present, Envox d.o.o.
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

#include <ctype.h>
#include <math.h>
#include <stdio.h>

#include <atomic>
#include <mutex>
#include <unordered_map>

#include <eez/conf-internal.h>

#include <scpi/scpi.h>

#include <bb3p-dib-module.h>

#include <bb3/tasks.h>
#include <bb3/debug_log.h>
#include <bb3/psu/power_channels.h>

#include "dib-generic.h"
#include "dib-scpi-client.h"

// libscpi, utils_private.h
extern "C" scpi_bool_t matchCommand(const char *pattern, const char *cmd, size_t len, int32_t *numbers, size_t numbers_len, int32_t default_value);

namespace eez {
namespace dib_generic {

static const int MAX_SUFFIXES = 8;

namespace {
bool matchMnemonic(const char *pattern, const char *str, size_t len);
}

////////////////////////////////////////////////////////////////////////////////

bool ScpiResult::getNumber(size_t index, float &value) const {
    if (index >= items.size()) {
        return false;
    }
    const Item &item = items[index];
    if (item.type != BB3P_SCPI_WIRE_TYPE_NUMBER && item.type != BB3P_SCPI_WIRE_TYPE_INT32) {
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
        item.type != BB3P_SCPI_WIRE_TYPE_INT32 &&
        item.type != BB3P_SCPI_WIRE_TYPE_NUMBER &&
        item.type != BB3P_SCPI_WIRE_TYPE_BOOL &&
        item.type != BB3P_SCPI_WIRE_TYPE_CHOICE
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
    if (index >= items.size() || items[index].type != BB3P_SCPI_WIRE_TYPE_CHOICE) {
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
    if (item.type != BB3P_SCPI_WIRE_TYPE_STRING && item.type != BB3P_SCPI_WIRE_TYPE_RAW && item.type != BB3P_SCPI_WIRE_TYPE_BLOCK) {
        return false;
    }
    text = item.text;
    return true;
}

////////////////////////////////////////////////////////////////////////////////

namespace {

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
};

// Command ids of the headers already looked up, per slot. The metadata is
// the module's for as long as the module is in the slot.
struct CommandIds {
    const Metadata *metadata = nullptr;
    std::unordered_map<std::string, int> ids;
};

std::mutex g_commandIdsMutex;
CommandIds g_commandIds[NUM_SLOTS];

std::atomic<uint32_t> g_forwardedCommandCount[NUM_SLOTS];

GenericModule *getModule(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= NUM_SLOTS) {
        return nullptr;
    }
    Module *module = g_slots[slotIndex];
    if (!module || module->moduleType < MODULE_TYPE_GENERIC) {
        return nullptr;
    }
    return (GenericModule *)module;
}

const Metadata *getMetadata(int slotIndex) {
    GenericModule *module = getModule(slotIndex);
    return module && module->assets ? (const Metadata *)(const void *)module->assets->metadata : nullptr;
}

// index of the command in the module metadata, -1 if the module doesn't have it
int findCommand(int slotIndex, const char *header) {
    const Metadata *metadata = getMetadata(slotIndex);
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

    int commandId = -1;
    size_t headerLength = strlen(header);
    int32_t numbers[MAX_SUFFIXES];
    for (uint32_t i = 0; i < metadata->scpiCommands.count; i++) {
        const char *pattern = (const char *)metadata->scpiCommands[i]->pattern;
        if (pattern && *pattern && matchCommand(pattern, header, headerLength, numbers, MAX_SUFFIXES, 1)) {
            commandId = (int)i;
            break;
        }
    }

    commandIds.ids[header] = commandId;
    return commandId;
}

int getNumSuffixes(const char *pattern) {
    int n = 0;
    for (; *pattern; pattern++) {
        if (*pattern == '#') {
            n++;
        }
    }
    return n > MAX_SUFFIXES ? MAX_SUFFIXES : n;
}

// SCPI short/long form match, e.g. "FUNCtion" matches FUNC and FUNCTION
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

bool hasWireType(uint16_t wireTypeMask, int wireType) {
    return (wireTypeMask & (1 << wireType)) != 0;
}

// Writes the argument as the parameter type (wire type + value), 0 or the
// SCPI error.
int encodeArg(const Metadata *metadata, const ScpiParamMetadata &paramMeta, const ScpiArg &arg, Writer &w) {
    uint16_t mask = paramMeta.wireTypeMask;

    switch (arg.kind) {
    case ScpiArg::KIND_NUMBER:
        if (hasWireType(mask, BB3P_SCPI_WIRE_TYPE_NUMBER)) {
            w.u8(BB3P_SCPI_WIRE_TYPE_NUMBER);
            w.u8(BB3P_SCPI_NUMBER_VALUE);
            w.f64(arg.number);
        } else if (hasWireType(mask, BB3P_SCPI_WIRE_TYPE_INT32)) {
            w.u8(BB3P_SCPI_WIRE_TYPE_INT32);
            w.i32((int32_t)lround(arg.number));
        } else if (hasWireType(mask, BB3P_SCPI_WIRE_TYPE_BOOL)) {
            w.u8(BB3P_SCPI_WIRE_TYPE_BOOL);
            w.u8(arg.number != 0 ? 1 : 0);
        } else if (hasWireType(mask, BB3P_SCPI_WIRE_TYPE_CHOICE)) {
            w.u8(BB3P_SCPI_WIRE_TYPE_CHOICE);
            w.i32((int32_t)lround(arg.number));
        } else {
            return SCPI_ERROR_DATA_TYPE_ERROR;
        }
        return 0;

    case ScpiArg::KIND_SPECIAL:
        if (!hasWireType(mask, BB3P_SCPI_WIRE_TYPE_NUMBER) || !(paramMeta.specialMask & (1 << arg.special))) {
            return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
        }
        w.u8(BB3P_SCPI_WIRE_TYPE_NUMBER);
        w.u8(arg.special);
        w.f64(0);
        return 0;

    case ScpiArg::KIND_TEXT:
        if (hasWireType(mask, BB3P_SCPI_WIRE_TYPE_CHOICE) && paramMeta.enumIndex < metadata->scpiEnums.count) {
            const ScpiEnumMetadata *scpiEnum = metadata->scpiEnums[paramMeta.enumIndex];
            for (uint32_t i = 0; i < scpiEnum->members.count; i++) {
                const ScpiEnumMemberMetadata *member = scpiEnum->members[i];
                if (matchMnemonic((const char *)member->name, (const char *)arg.data, arg.length)) {
                    w.u8(BB3P_SCPI_WIRE_TYPE_CHOICE);
                    w.i32(member->value);
                    return 0;
                }
            }
            if (!hasWireType(mask, BB3P_SCPI_WIRE_TYPE_STRING)) {
                return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
            }
        }
        if (hasWireType(mask, BB3P_SCPI_WIRE_TYPE_STRING) || hasWireType(mask, BB3P_SCPI_WIRE_TYPE_RAW)) {
            if (arg.length > 0xFFFF) {
                return SCPI_ERROR_TOO_MUCH_DATA;
            }
            w.u8(hasWireType(mask, BB3P_SCPI_WIRE_TYPE_STRING) ? BB3P_SCPI_WIRE_TYPE_STRING : BB3P_SCPI_WIRE_TYPE_RAW);
            w.u16((uint16_t)arg.length);
            w.bytes(arg.data, arg.length);
            return 0;
        }
        return SCPI_ERROR_DATA_TYPE_ERROR;

    case ScpiArg::KIND_BLOCK:
        if (!hasWireType(mask, BB3P_SCPI_WIRE_TYPE_BLOCK)) {
            return SCPI_ERROR_DATA_TYPE_ERROR;
        }
        w.u8(BB3P_SCPI_WIRE_TYPE_BLOCK);
        w.u32(arg.length);
        w.bytes(arg.data, arg.length);
        return 0;
    }

    return SCPI_ERROR_DATA_TYPE_ERROR;
}

// Request body (see BB3P_FIELD_TAG_SCPI_REQUEST): the channel goes where the
// addressing of the command expects it, the arguments are the other
// parameters in order. Returns 0 or the SCPI error.
int encodeRequest(const Metadata *metadata, uint16_t commandId, const char *header, int channel, std::initializer_list<ScpiArg> args, std::vector<uint8_t> &request) {
    const ScpiCommandMetadata *meta = metadata->scpiCommands[commandId];
    uint8_t addressingKind = meta->addressing.kind;
    int addressingIndex = meta->addressing.index;

    bool channelInLocalChannel =
        addressingKind == BB3P_SCPI_ADDRESSING_POWER_CHANNEL_PARAM ||
        addressingKind == BB3P_SCPI_ADDRESSING_POWER_CHANNEL_SUFFIX ||
        addressingKind == BB3P_SCPI_ADDRESSING_SELECTED ||
        addressingKind == BB3P_SCPI_ADDRESSING_INTERNAL;

    Writer w{ request };

    w.u16(commandId);
    w.u8(channelInLocalChannel && channel >= 0 ? (uint8_t)channel : BB3P_SCPI_NO_CHANNEL);

    // header suffixes from the header text, except the one used for the
    // addressing
    int32_t numbers[MAX_SUFFIXES];
    int numSuffixes = getNumSuffixes((const char *)meta->pattern);
    matchCommand((const char *)meta->pattern, header, strlen(header), numbers, MAX_SUFFIXES, 1);
    bool isAddressingSuffix =
        addressingKind == BB3P_SCPI_ADDRESSING_POWER_CHANNEL_SUFFIX ||
        addressingKind == BB3P_SCPI_ADDRESSING_SLOT_SUFFIX;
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

        if (addressingKind == BB3P_SCPI_ADDRESSING_POWER_CHANNEL_PARAM && (int)i == addressingIndex) {
            // the channel is in local_channel
            w.u8(BB3P_SCPI_WIRE_TYPE_NONE);
            continue;
        }

        if (paramMeta.flags & SCPI_PARAM_FLAG_CALIBRATION_PASSWORD) {
            // checked by BB3+, BB3+ itself doesn't need it
            w.u8(BB3P_SCPI_WIRE_TYPE_NONE);
            continue;
        }

        if (addressingKind == BB3P_SCPI_ADDRESSING_CHANNEL_LIST_PARAM && (int)i == addressingIndex) {
            if (channel < 0) {
                return SCPI_ERROR_HARDWARE_MISSING;
            }
            w.u8(BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST);
            w.u8(1);
            w.u8((uint8_t)channel);
            continue;
        }

        if (paramMeta.flags & SCPI_PARAM_FLAG_LIST) {
            // all the remaining arguments
            if (arg == args.end()) {
                if (!(paramMeta.flags & SCPI_PARAM_FLAG_OPTIONAL)) {
                    return SCPI_ERROR_MISSING_PARAMETER;
                }
                w.u8(BB3P_SCPI_WIRE_TYPE_NONE);
                continue;
            }
            w.u8(BB3P_SCPI_WIRE_TYPE_LIST);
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
            w.u8(BB3P_SCPI_WIRE_TYPE_NONE);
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
    if (meta->response.count == 0) {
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
// of its enum member in the text). Returns 0 or the SCPI error.
int decodeResponse(const Metadata *metadata, const ScpiCommandMetadata *meta, const std::vector<uint8_t> &response, ScpiResult *result) {
    Reader r{ response.data(), response.data() + response.size() };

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
        item.special = BB3P_SCPI_NUMBER_VALUE;
        item.number = 0;

        if (!r.bytes(&item.type, sizeof(item.type))) {
            return SCPI_ERROR_HARDWARE_ERROR;
        }

        bool ok = true;
        switch (item.type) {
        case BB3P_SCPI_WIRE_TYPE_INT32:
        case BB3P_SCPI_WIRE_TYPE_CHOICE: {
            int32_t value = 0;
            ok = r.bytes(&value, sizeof(value));
            item.number = value;
            if (ok && item.type == BB3P_SCPI_WIRE_TYPE_CHOICE) {
                const char *name = getChoiceName(metadata, meta, i, value);
                if (name) {
                    item.text = name;
                }
            }
            break;
        }
        case BB3P_SCPI_WIRE_TYPE_NUMBER:
            ok = r.bytes(&item.special, sizeof(item.special)) && r.bytes(&item.number, sizeof(item.number));
            break;
        case BB3P_SCPI_WIRE_TYPE_BOOL: {
            uint8_t value = 0;
            ok = r.bytes(&value, sizeof(value));
            item.number = value ? 1 : 0;
            break;
        }
        case BB3P_SCPI_WIRE_TYPE_STRING:
        case BB3P_SCPI_WIRE_TYPE_RAW: {
            uint16_t length = 0;
            ok = r.bytes(&length, sizeof(length)) && (size_t)(r.end - r.p) >= length;
            if (ok) {
                item.text.assign((const char *)r.p, length);
                r.p += length;
            }
            break;
        }
        case BB3P_SCPI_WIRE_TYPE_BLOCK: {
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

} // namespace

////////////////////////////////////////////////////////////////////////////////

ScpiClient::ScpiClient(int slotIndex_, int channel_)
    : slotIndex(slotIndex_), channel(channel_)
{
}

ScpiClient::ScpiClient(ChannelAddress channelAddress)
    : slotIndex(channelAddress.slotIndex), channel(channelAddress.subchannelIndex)
{
}

bool ScpiClient::has(const char *header) const {
    return findCommand(slotIndex, header) != -1 && getScpiTransport(slotIndex) != nullptr;
}

int ScpiClient::command(const char *header, std::initializer_list<ScpiArg> args) const {
    return execute(header, args, nullptr);
}

int ScpiClient::query(const char *header, std::initializer_list<ScpiArg> args, ScpiResult &result) const {
    result.items.clear();
    return execute(header, args, &result);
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

int ScpiClient::queryBool(const char *header, std::initializer_list<ScpiArg> args, bool &value) const {
    ScpiResult result;
    int err = query(header, args, result);
    if (err) {
        return err;
    }
    return result.getBool(0, value) ? 0 : SCPI_ERROR_HARDWARE_ERROR;
}

int ScpiClient::queryText(const char *header, std::initializer_list<ScpiArg> args, std::string &text) const {
    ScpiResult result;
    int err = query(header, args, result);
    if (err) {
        return err;
    }
    return result.getText(0, text) ? 0 : SCPI_ERROR_HARDWARE_ERROR;
}

int ScpiClient::execute(const char *header, std::initializer_list<ScpiArg> args, ScpiResult *result) const {
    if (isPsuThread()) {
        // the PSU thread exchanges the frames, it can't wait for the response
        printf("ScpiClient: %s called from the PSU thread\n", header);
        return SCPI_ERROR_EXECUTION_ERROR;
    }

    int commandId = findCommand(slotIndex, header);
    if (commandId == -1) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }

    DibScpiTransport *transport = getScpiTransport(slotIndex);
    if (!transport) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }

    const Metadata *metadata = getMetadata(slotIndex);
    const ScpiCommandMetadata *meta = metadata->scpiCommands[commandId];

    std::vector<uint8_t> request;
    int err = encodeRequest(metadata, (uint16_t)commandId, header, channel, args, request);
    if (err) {
        return err;
    }

    // the target module applies the command on the DIB SYNC sent after it,
    // together with the other commands sent while a group is open
    bool applyOnDibSync = (meta->flags & SCPI_COMMAND_FLAG_APPLY_ON_DIB_SYNC) != 0;
    if (applyOnDibSync) {
        beginDibSyncGroup();
    }

    uint64_t startTimeUs = DebugLogEnabled(debug_log::LEVEL_DIB) ? debug_log::getTimeUs() : 0;

    std::vector<uint8_t> response;
    auto transactResult = transport->transact(request, meta->timeoutMs, response);

    if (applyOnDibSync) {
        bool slots[NUM_SLOTS] = {};
        slots[slotIndex] = true;
        endDibSyncGroup(slots);
    }

    if (transactResult == DibScpiTransport::RESULT_OK) {
        err = decodeResponse(metadata, meta, response, result);
        if (err && channel >= 0) {
            err = toPowerChannelError(err, psu::power_channels::getPowerChannelIndex(ChannelAddress(slotIndex, channel)));
        }
    } else if (transactResult == DibScpiTransport::RESULT_TOO_LARGE) {
        err = SCPI_ERROR_TOO_MUCH_DATA;
    } else if (transactResult == DibScpiTransport::RESULT_TIMEOUT) {
        printf("ScpiClient: no response from slot %d for %s\n", slotIndex + 1, header);
        err = SCPI_ERROR_HARDWARE_ERROR;
    } else {
        err = SCPI_ERROR_HARDWARE_MISSING;
    }

    if (DebugLogEnabled(debug_log::LEVEL_DIB)) {
        debug_log::Record record(debug_log::LEVEL_DIB, "dib");
        if (err) {
            record.severity("error");
        }
        record.slot(slotIndex);
        record.str("type", "scpi-client");
        record.str("cmd", header);
        if (channel >= 0) {
            record.num("ch", channel);
        }
        record.num("err", err);
        record.num("durationUs", debug_log::getTimeUs() - startTimeUs);
        record.write();
    }

    return err;
}

////////////////////////////////////////////////////////////////////////////////

int toPowerChannelError(int err, int powerChannelIndex) {
    // the errors with a CH1 .. CH6 variant
    static const int16_t CH1_ERRORS[] = {
        SCPI_ERROR_CH1_FAULT_DETECTED,
        SCPI_ERROR_CH1_OUTPUT_FAULT_DETECTED,
        SCPI_ERROR_CH1_IOEXP_TEST_FAILED,
        SCPI_ERROR_CH1_ADC_TEST_FAILED,
        SCPI_ERROR_CH1_DAC_TEST_FAILED,
        SCPI_ERROR_CH1_DOWN_PROGRAMMER_SWITCHED_OFF,
        SCPI_ERROR_EXTERNAL_VOLTAGE_ON_CH1_DETECTED,
        SCPI_ERROR_CH1_TEMP_SENSOR_TEST_FAILED,
        SCPI_ERROR_CH1_MODULE_FAULT_DETECTED
    };

    if (powerChannelIndex <= 0 || powerChannelIndex >= 6) {
        return err;
    }
    for (size_t i = 0; i < sizeof(CH1_ERRORS) / sizeof(CH1_ERRORS[0]); i++) {
        if (err == CH1_ERRORS[i]) {
            return err > 0 ? err + powerChannelIndex : err - powerChannelIndex;
        }
    }
    return err;
}

void onCommandForwarded(int slotIndex) {
    if (slotIndex >= 0 && slotIndex < NUM_SLOTS) {
        g_forwardedCommandCount[slotIndex]++;
    }
}

uint32_t getForwardedCommandCount(int slotIndex) {
    return slotIndex >= 0 && slotIndex < NUM_SLOTS ? g_forwardedCommandCount[slotIndex].load() : 0;
}

} // namespace dib_generic
} // namespace eez
