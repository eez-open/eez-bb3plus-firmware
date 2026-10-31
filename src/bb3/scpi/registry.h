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

#include <memory>
#include <vector>

#include <scpi/scpi.h>

#include <bb3/module/module-metadata.h>

// Registry of all SCPI commands: BB3+ built-in commands combined with the
// commands of the loaded modules (from the module metadata).
//
// Each registry entry is one command pattern with all its providers: the
// built-in handler and every slot whose module defines that pattern. The
// libscpi command table is generated from the registry. An entry with only
// the built-in provider keeps its built-in callback, an entry with a module
// provider gets scpi_cmd_dispatch, which finds the target of the command and
// calls the built-in handler or forwards the command to the module.
//
// Adding and removing module commands never waits for the commands being
// executed: it creates a new table, and each SCPI context starts using it at
// its next input (beginInput). Old table is freed when no context uses it.

namespace eez {
namespace scpi {

// Module SCPI data, shared by all the tables that contain its commands
struct ModuleScpi {
    int slotIndex;
    const modules::Metadata *metadata;
    // choice table (libscpi format) for each enum from the metadata
    std::vector<std::vector<scpi_choice_def_t>> enumChoices;

    const scpi_choice_def_t *getEnumChoices(uint16_t enumIndex) const;
    const char *getEnumMemberName(uint16_t enumIndex, int32_t value) const;
};

struct ScpiModuleProvider {
    std::shared_ptr<const ModuleScpi> module;
    uint16_t commandId; // index in metadata scpiCommands
    const modules::ScpiCommandMetadata *meta;
};

struct ScpiRegistryEntry {
    const char *pattern;
    // built-in handler, nullptr if the command is not built-in
    scpi_command_callback_t builtinCallback;
    // module providers in slot order, all with the same addressing
    std::vector<ScpiModuleProvider> modules;

    const ScpiModuleProvider *findModuleProvider(int slotIndex) const;
};

struct ScpiTable {
    std::vector<ScpiRegistryEntry> entries;
    // libscpi command list, tag is the index in entries
    std::vector<scpi_command_t> commands;
};

// Registers a context so it gets the current table. Called from
// scpi::init after SCPI_Init.
void registerContext(scpi_t *context);

// Called by the context at the start of its input, switches the context to
// the newest table if the registry was changed.
void beginInput(scpi_t *context);

// Entry of the command being executed in the context
const ScpiRegistryEntry *getCurrentEntry(scpi_t *context);

// The provider in the slot of an entry whose pattern matches the header of the
// command being executed in the context, nullptr if none: the same command of
// a module of another type, with another pattern (e.g. without the optional
// parts), for a power channel in the tracking group (dispatch.cpp).
const ScpiModuleProvider *findModuleProviderByHeader(scpi_t *context, int slotIndex);

// Adds/removes module commands. Can be called from any thread.
void registerModuleCommands(int slotIndex, const modules::Metadata *metadata);
void unregisterModuleCommands(int slotIndex);
// The module SCPI data of the slot registered now, for a reload of the module
// (Module::reload): expired once no table (no context) uses it any more, then
// its metadata can be freed.
std::weak_ptr<const ModuleScpi> getModuleScpi(int slotIndex);

// Callback of the entries with a module provider (dispatch.cpp)
scpi_result_t scpi_cmd_dispatch(scpi_t *context);

// Callback of the entries with only the built-in handler: runs it in the
// background thread (sequencing.h)
scpi_result_t scpi_cmd_builtin(scpi_t *context);

} // namespace scpi
} // namespace eez
