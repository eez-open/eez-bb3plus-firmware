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

#include <stdio.h>
#include <string.h>

#include <map>
#include <mutex>
#include <string>

#include <bb3-module.h>

#include <bb3/module/module.h>
#include <bb3/debug_log.h>
#include <bb3/scpi/scpi.h>
#include <bb3/scpi/registry.h>
#include <bb3/scpi/sequencing.h>

namespace eez {
namespace scpi {

using modules::Metadata;
using modules::ScpiCommandMetadata;
using modules::ScpiEnumMetadata;

////////////////////////////////////////////////////////////////////////////////

const scpi_choice_def_t *ModuleScpi::getEnumChoices(uint16_t enumIndex) const {
    if (enumIndex >= enumChoices.size()) {
        return nullptr;
    }
    return enumChoices[enumIndex].data();
}

const char *ModuleScpi::getEnumMemberName(uint16_t enumIndex, int32_t value) const {
    const scpi_choice_def_t *choices = getEnumChoices(enumIndex);
    if (choices) {
        for (; choices->name; choices++) {
            if (choices->tag == value) {
                return choices->name;
            }
        }
    }
    return nullptr;
}

const ScpiModuleProvider *ScpiRegistryEntry::findModuleProvider(int slotIndex) const {
    for (const auto &provider : modules) {
        if (provider.module->slotIndex == slotIndex) {
            return &provider;
        }
    }
    return nullptr;
}

////////////////////////////////////////////////////////////////////////////////

namespace {

struct ContextState {
    scpi_t *context;
    std::shared_ptr<const ScpiTable> table;
};

static const int MAX_CONTEXTS = 16;

std::mutex g_mutex;
std::shared_ptr<const ScpiTable> g_latestTable;
std::shared_ptr<const ModuleScpi> g_modules[NUM_SLOTS];
ContextState g_contexts[MAX_CONTEXTS];
int g_numContexts;

bool isSameAddressing(const ScpiCommandMetadata *a, const ScpiCommandMetadata *b) {
    return a->addressing.kind == b->addressing.kind && a->addressing.index == b->addressing.index;
}

// call with g_mutex locked
std::shared_ptr<const ScpiTable> buildTable() {
    auto table = std::make_shared<ScpiTable>();

    std::map<std::string, size_t> entryIndexes;

    // built-in commands first, in their original order
    for (const scpi_command_t *command = scpi::getBuiltinCommands(); command->pattern; command++) {
        if (entryIndexes.find(command->pattern) == entryIndexes.end()) {
            entryIndexes[command->pattern] = table->entries.size();
        }
        table->entries.push_back(ScpiRegistryEntry{ command->pattern, command->callback, {} });
    }

    // then module commands, in slot order
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        auto &module = g_modules[slotIndex];
        if (!module) {
            continue;
        }

        const Metadata *metadata = module->metadata;
        for (uint32_t commandId = 0; commandId < metadata->scpiCommands.count; commandId++) {
            const ScpiCommandMetadata *meta = metadata->scpiCommands[commandId];
            const char *pattern = (const char *)meta->pattern;
            // Not in the command tree: a command with the addressing BB3 is
            // never sent to the module (BB3+ implements it, the module only
            // declares it), an internal command is called only by BB3+ itself
            // (module-scpi-client.h). See "SCPI transport" in
            // docs/module_protocol.md.
            if (!pattern || !*pattern || meta->addressing.kind == BB3_SCPI_ADDRESSING_BB3 || meta->addressing.kind == BB3_SCPI_ADDRESSING_INTERNAL) {
                continue;
            }

            size_t entryIndex;
            auto it = entryIndexes.find(pattern);
            if (it == entryIndexes.end()) {
                entryIndex = table->entries.size();
                entryIndexes[pattern] = entryIndex;
                table->entries.push_back(ScpiRegistryEntry{ pattern, nullptr, {} });
            } else {
                entryIndex = it->second;
            }

            auto &entry = table->entries[entryIndex];

            // target is found before the provider is chosen, so all the
            // module providers must use the same addressing
            if (!entry.modules.empty() && !isSameAddressing(entry.modules[0].meta, meta)) {
                debug_log::report("warning", "scpi", slotIndex, "SCPI command %s from slot %d not registered: addressing is different than in slot %d",
                    pattern, slotIndex + 1, entry.modules[0].module->slotIndex + 1);
                continue;
            }

            entry.modules.push_back(ScpiModuleProvider{ module, (uint16_t)commandId, meta });
        }
    }

    table->commands.reserve(table->entries.size() + 1);
    for (size_t i = 0; i < table->entries.size(); i++) {
        const auto &entry = table->entries[i];
        scpi_command_t command;
        command.pattern = entry.pattern;
        command.callback = entry.modules.empty() ? scpi_cmd_builtin : scpi_cmd_dispatch;
        command.tag = (int32_t)i;
        table->commands.push_back(command);
    }
    scpi_command_t end = SCPI_CMD_LIST_END;
    table->commands.push_back(end);

    return table;
}

// call with g_mutex locked
const std::shared_ptr<const ScpiTable> &getLatestTable() {
    if (!g_latestTable) {
        g_latestTable = buildTable();
    }
    return g_latestTable;
}

// call with g_mutex locked
ContextState *findContextState(scpi_t *context) {
    for (int i = 0; i < g_numContexts; i++) {
        if (g_contexts[i].context == context) {
            return &g_contexts[i];
        }
    }
    return nullptr;
}

std::shared_ptr<const ModuleScpi> createModuleScpi(int slotIndex, const Metadata *metadata) {
    auto module = std::make_shared<ModuleScpi>();
    module->slotIndex = slotIndex;
    module->metadata = metadata;

    module->enumChoices.resize(metadata->scpiEnums.count);
    for (uint32_t enumIndex = 0; enumIndex < metadata->scpiEnums.count; enumIndex++) {
        const ScpiEnumMetadata *scpiEnum = metadata->scpiEnums[enumIndex];
        auto &choices = module->enumChoices[enumIndex];
        for (uint32_t i = 0; i < scpiEnum->members.count; i++) {
            auto member = scpiEnum->members[i];
            choices.push_back(scpi_choice_def_t{ (const char *)member->name, member->value });
        }
        choices.push_back(SCPI_CHOICE_LIST_END);
    }

    return module;
}

} // namespace

////////////////////////////////////////////////////////////////////////////////

void registerContext(scpi_t *context) {
    std::lock_guard<std::mutex> lock(g_mutex);

    ContextState *state = findContextState(context);
    if (!state) {
        if (g_numContexts == MAX_CONTEXTS) {
            debug_log::report("error", "scpi", -1, "Too many SCPI contexts");
            return;
        }
        state = &g_contexts[g_numContexts++];
        state->context = context;
    }

    state->table = getLatestTable();
    context->cmdlist = state->table->commands.data();
}

void beginInput(scpi_t *context) {
    std::lock_guard<std::mutex> lock(g_mutex);

    ContextState *state = findContextState(context);
    if (state) {
        auto &latest = getLatestTable();
        if (state->table != latest) {
            // the previous table is freed here if no other context uses it
            state->table = latest;
            context->cmdlist = state->table->commands.data();
        }
    }
}

const ScpiRegistryEntry *getCurrentEntry(scpi_t *context) {
    const scpi_command_t *command = context->param_list.cmd;
    if (!command) {
        return nullptr;
    }

    std::lock_guard<std::mutex> lock(g_mutex);

    ContextState *state = findContextState(context);
    if (!state || !state->table) {
        return nullptr;
    }

    // the context uses its table until its next input, so the entry stays
    // valid while the command is executed
    if (command->tag < 0 || (size_t)command->tag >= state->table->entries.size()) {
        return nullptr;
    }
    return &state->table->entries[command->tag];
}

const ScpiModuleProvider *findModuleProviderByHeader(scpi_t *context, int slotIndex) {
    const scpi_const_buffer_t &header = context->param_list.cmd_raw;

    std::lock_guard<std::mutex> lock(g_mutex);

    ContextState *state = findContextState(context);
    if (!state || !state->table) {
        return nullptr;
    }

    for (const auto &entry : state->table->entries) {
        const ScpiModuleProvider *provider = entry.findModuleProvider(slotIndex);
        if (provider && SCPI_Match(entry.pattern, header.data, header.length)) {
            return provider;
        }
    }
    return nullptr;
}

scpi_result_t scpi_cmd_builtin(scpi_t *context) {
    const ScpiRegistryEntry *entry = getCurrentEntry(context);
    if (!entry || !entry->builtinCallback) {
        SCPI_ErrorPush(context, SCPI_ERROR_SYSTEM_ERROR);
        return SCPI_RES_ERR;
    }
    return runBuiltin(context, entry->builtinCallback);
}

void registerModuleCommands(int slotIndex, const Metadata *metadata) {
    if (slotIndex < 0 || slotIndex >= NUM_SLOTS || !metadata) {
        return;
    }

    auto module = createModuleScpi(slotIndex, metadata);

    std::lock_guard<std::mutex> lock(g_mutex);
    g_modules[slotIndex] = module;
    g_latestTable = buildTable();

    if (DebugLogEnabled(debug_log::LEVEL_BASIC)) {
        debug_log::message(debug_log::LEVEL_BASIC, "scpi", "info", slotIndex, "%u command(s) registered", (unsigned)metadata->scpiCommands.count);
    }
}

std::weak_ptr<const ModuleScpi> getModuleScpi(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= NUM_SLOTS) {
        return {};
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_modules[slotIndex];
}

void unregisterModuleCommands(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= NUM_SLOTS) {
        return;
    }

    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_modules[slotIndex]) {
        return;
    }
    g_modules[slotIndex].reset();
    g_latestTable = buildTable();

    if (DebugLogEnabled(debug_log::LEVEL_BASIC)) {
        debug_log::message(debug_log::LEVEL_BASIC, "scpi", "info", slotIndex, "commands unregistered");
    }
}

} // namespace scpi
} // namespace eez
