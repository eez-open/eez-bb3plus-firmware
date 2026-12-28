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

#pragma once

#include <stdint.h>
#include <string.h>

#include <initializer_list>
#include <string>
#include <vector>

#include "module.h"

// BB3+ as a SCPI client of its modules: the BB3+ code that controls a
// module (function generator, trigger, lists, status polling, ...) calls the
// module SCPI commands, the same ones an external application uses.
//
// The commands don't go through the BB3+ SCPI parser: the request (see "SCPI
// transport" in docs/module_protocol.md) is built directly from the
// command definition in the module metadata and the response items are
// returned as typed values. A command is given by its header, as in the SCPI
// text (short or long form, with the suffix numbers it needs), e.g.
//
//     ScpiClient scpi(channelAddress);
//     int err = scpi.command("VOLT:FUNC:FREQ", { 10.0f });
//     float max;
//     err = scpi.queryNumber("VOLT:FUNC:FREQ?", { BB3_SCPI_NUMBER_MAX }, max);
//
// The channel is always the one given to the client (never the selected
// channel), the errors are returned (they don't go to any SCPI error queue).
// The calls wait for the module response, so they can't be made from the control
// thread (it exchanges the frames with the modules).
//
// The runtime commands (bb3_runtime_command_t, e.g. *STB?, INITiate) are not
// in the module metadata, every module has them:
//
//     int stb;
//     err = ScpiClient(slotIndex).queryInt(BB3_RUNTIME_COMMAND_STB, stb);

namespace eez {
namespace modules {

struct ModuleComm;
struct Metadata;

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

    ScpiArg(double value) : kind(KIND_NUMBER), number(value) {}
    ScpiArg(float value) : kind(KIND_NUMBER), number(value) {}
    ScpiArg(int value) : kind(KIND_NUMBER), number(value) {}
    ScpiArg(unsigned value) : kind(KIND_NUMBER), number(value) {}
    ScpiArg(bool value) : kind(KIND_NUMBER), number(value ? 1 : 0) {}
    // MIN, MAX or DEF
    ScpiArg(bb3_scpi_special_number_t special_) : kind(KIND_SPECIAL), special(special_) {}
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
    bb3_scpi_special_number_t special = BB3_SCPI_NUMBER_VALUE;
    const void *data = nullptr;
    uint32_t length = 0;
};

/// The arguments of a request: an array or a vector (not copied,
/// they must live while the request is built).
struct ScpiArgs {
    ScpiArgs(const ScpiArg *args, size_t count) : first(args), last(args + count) {}
    ScpiArgs(const std::vector<ScpiArg> &args) : first(args.data()), last(args.data() + args.size()) {}

    const ScpiArg *begin() const { return first; }
    const ScpiArg *end() const { return last; }

private:
    const ScpiArg *first;
    const ScpiArg *last;
};

/// Response items of a module SCPI query.
struct ScpiResult {
    struct Item {
        bb3_scpi_wire_type_t type;
        bb3_scpi_special_number_t special; // NUMBER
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
    // channelIndex is the module channel index, -1 for the commands
    // of the module without a channel
    explicit ScpiClient(int slotIndex, int channelIndex = -1);
    explicit ScpiClient(ChannelAddress channelAddress);

    // the module defines the command and it can be sent now
    bool has(const char *header) const;

    int command(const char *header, std::initializer_list<ScpiArg> args = {}) const;

    // A change the user makes outside of the SCPI parser (a page, the user
    // switch, MQTT): the rules of coupling and tracking apply as for the same
    // command over SCPI (bb3/scpi/dispatch.cpp). A command refused in a
    // coupled pair returns 312 (e.g. a setting of the follower), one refused
    // while tracked 313, and a tracking group command for a tracked power
    // channel goes to all the tracked power channels whose module has it as a
    // group command. The output of one of the split rails switches both, or none
    // if one refuses it. If the group has modules of different types, a number
    // argument is checked against the range of every channel first (the
    // query of the command with MIN and MAX) and refused with -222 before
    // anything is sent, MIN and MAX are the values all of them take. Then this
    // channel first (nothing else is sent if it fails), the others even if
    // one fails, the first error is returned, errorPowerChannelIndex is set to
    // the channel that refused it, not changed if it is the addressed one. Internal
    // changes (e.g. the outputs off of a protection, a profile recall) use command.
    int userCommand(const char *header, std::initializer_list<ScpiArg> args = {}, int *errorPowerChannelIndex = nullptr) const;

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

    // The runtime commands, for the module (the channel of the client is not
    // used).
    int command(bb3_runtime_command_t runtimeCommand) const;
    int query(bb3_runtime_command_t runtimeCommand, ScpiResult &result) const;
    int queryInt(bb3_runtime_command_t runtimeCommand, int &value) const;

private:
    int slotIndex;
    int channelIndex;

    int execute(const char *header, ScpiArgs args, ScpiResult *result) const;
    int execute(bb3_runtime_command_t runtimeCommand, ScpiResult *result) const;
    int transact(const char *header, const std::vector<uint8_t> &request, uint32_t timeoutMs, bool applyOnSync, const ScpiCommandMetadata *meta, ScpiResult *result) const;
};

/// A runtime command in Module::start, before the control thread exchanges
/// the frames with the module: at boot, and at the resync of a module that
/// never responded (the control thread runs, but it ignores the module until
/// Module::started is set). The request goes with a blocking exchange
/// (ModuleComm::transactScpiBlocking), e.g. SYSTem:CHANnel:CATalog?. Returns 0
/// or the SCPI error.
int queryAtBoot(ModuleComm &comm, bb3_runtime_command_t runtimeCommand, ScpiResult &result);

/// A command forwarded to the module by the BB3+ SCPI parser (the user, a
/// script, a module flow) changed something in the module: BB3+ refreshes what
/// it keeps from the module (e.g. the function generator parameters).
/// Called by bb3/scpi/dispatch.cpp.
void onCommandForwarded(int slotIndex);

/// Number of the commands forwarded to the module in the slot so far, see
/// onCommandForwarded.
uint32_t getForwardedCommandCount(int slotIndex);

/// The module is taken out of the slot: what is known about its commands is
/// forgotten.
void forgetCommands(int slotIndex);

} // namespace modules
} // namespace eez
