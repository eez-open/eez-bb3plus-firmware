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

#pragma once

#include <stdint.h>
#include <string.h>

#include <initializer_list>
#include <string>
#include <vector>

#include <bb3/index.h>

// BB3+ as a SCPI client of its DIB modules: the BB3+ code that controls a
// module (function generator, trigger, lists, status polling, ...) calls the
// module SCPI commands, the same ones an external application uses.
//
// The commands don't go through the BB3+ SCPI parser: the request (see
// BB3P_FIELD_TAG_SCPI_REQUEST in bb3p-dib-module.h) is built directly from the
// command definition in the module metadata and the response items are
// returned as typed values. A command is given by its header, as in the SCPI
// text (short or long form, with the suffix numbers it needs), e.g.
//
//     ScpiClient scpi(channelAddress);
//     int err = scpi.command("VOLT:FUNC:FREQ", { 10.0f });
//     float max;
//     err = scpi.queryNumber("VOLT:FUNC:FREQ?", { ScpiArg::MAXIMUM }, max);
//
// The channel is always the one given to the client (never the selected
// channel), the errors are returned (they don't go to any SCPI error queue).
// The calls wait for the module response, so they can't be made from the PSU
// thread (it exchanges the frames with the modules).

namespace eez {
namespace dib_generic {

/// Argument of a module SCPI command. It is converted to the type of the
/// parameter from the module metadata: a number is also accepted by the
/// integer, boolean and choice parameters, a text is a mnemonic for a choice
/// parameter (e.g. "FUNC") and the text for a string parameter.
struct ScpiArg {
    enum Kind {
        KIND_NUMBER,
        KIND_SPECIAL,
        KIND_TEXT,
        KIND_BLOCK
    };

    // special numbers, BB3P_SCPI_NUMBER_...
    enum Special {
        MINIMUM = 1,
        MAXIMUM = 2,
        DEFAULT = 3
    };

    ScpiArg(double value) : kind(KIND_NUMBER), number(value) {}
    ScpiArg(float value) : kind(KIND_NUMBER), number(value) {}
    ScpiArg(int value) : kind(KIND_NUMBER), number(value) {}
    ScpiArg(unsigned value) : kind(KIND_NUMBER), number(value) {}
    ScpiArg(bool value) : kind(KIND_NUMBER), number(value ? 1 : 0) {}
    ScpiArg(Special special_) : kind(KIND_SPECIAL), special((uint8_t)special_) {}
    ScpiArg(const char *text) : kind(KIND_TEXT), data(text), length((uint32_t)strlen(text)) {}

    static ScpiArg block(const void *data, uint32_t length) {
        ScpiArg arg("");
        arg.kind = KIND_BLOCK;
        arg.data = data;
        arg.length = length;
        return arg;
    }

    Kind kind;
    double number = 0;
    uint8_t special = 0;
    const void *data = nullptr;
    uint32_t length = 0;
};

/// Response items of a module SCPI query.
struct ScpiResult {
    struct Item {
        uint8_t type; // BB3P_SCPI_WIRE_TYPE_...
        uint8_t special; // NUMBER: BB3P_SCPI_NUMBER_...
        double number; // NUMBER, INT32, BOOL and CHOICE (enum member value)
        std::string text; // STRING, RAW, BLOCK and CHOICE (enum member name)
    };

    std::vector<Item> items;

    size_t count() const { return items.size(); }

    // false if there is no such item or it is not of a suitable type
    bool getNumber(size_t index, float &value) const;
    bool getInt(size_t index, int &value) const;
    bool getBool(size_t index, bool &value) const;
    bool getText(size_t index, std::string &text) const;
    // the index in mnemonics (short form, e.g. "FIX", "FUNC") of the choice,
    // by the name of its enum member (the enum values differ by module)
    bool getChoice(size_t index, const char *const *mnemonics, int count, int &value) const;
};

/// Module SCPI commands for one channel of the module in the slot. The methods
/// return 0 or the SCPI error (from the module, or e.g.
/// SCPI_ERROR_HARDWARE_MISSING if the module doesn't have the command).
class ScpiClient {
public:
    // channel is the module channel index (subchannel), -1 for the commands
    // of the module without a channel
    explicit ScpiClient(int slotIndex, int channel = -1);
    explicit ScpiClient(ChannelAddress channelAddress);

    // the module defines the command and it can be sent now
    bool has(const char *header) const;

    int command(const char *header, std::initializer_list<ScpiArg> args = {}) const;

    int query(const char *header, std::initializer_list<ScpiArg> args, ScpiResult &result) const;
    int query(const char *header, ScpiResult &result) const {
        return query(header, {}, result);
    }

    // queries with one response item
    int queryNumber(const char *header, std::initializer_list<ScpiArg> args, float &value) const;
    int queryNumber(const char *header, float &value) const {
        return queryNumber(header, {}, value);
    }
    int queryInt(const char *header, std::initializer_list<ScpiArg> args, int &value) const;
    int queryInt(const char *header, int &value) const {
        return queryInt(header, {}, value);
    }
    int queryBool(const char *header, std::initializer_list<ScpiArg> args, bool &value) const;
    int queryBool(const char *header, bool &value) const {
        return queryBool(header, {}, value);
    }
    int queryText(const char *header, std::initializer_list<ScpiArg> args, std::string &text) const;
    int queryText(const char *header, std::string &text) const {
        return queryText(header, {}, text);
    }

private:
    int slotIndex;
    int channel;

    int execute(const char *header, std::initializer_list<ScpiArg> args, ScpiResult *result) const;
};

/// The modules report the errors of a channel as the errors of CH1 (e.g.
/// SCPI_ERROR_CH1_FAULT_DETECTED, they don't know the CHn of their channels):
/// the error of the power channel (CHn), the other errors as they are.
int toPowerChannelError(int err, int powerChannelIndex);

/// A command forwarded to the module by the BB3+ SCPI parser (the user, a
/// script, a module flow) changed something in the module: BB3+ refreshes what
/// it keeps from the module (e.g. the function generator parameters).
/// Called by bb3/scpi/dispatch.cpp.
void onCommandForwarded(int slotIndex);

/// Number of the commands forwarded to the module in the slot so far, see
/// onCommandForwarded.
uint32_t getForwardedCommandCount(int slotIndex);

} // namespace dib_generic
} // namespace eez
