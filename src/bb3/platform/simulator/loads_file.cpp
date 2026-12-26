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

#if defined(EEZ_PLATFORM_SIMULATOR)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <filesystem>
#include <string>

#include <bb3/firmware.h>
#include <bb3/debug_log.h>
#include <bb3/module/module.h>
#include <bb3/profile.h>
#include <bb3/storage/file.h>
#include <bb3/storage/storage.h>
#include <bb3/platform/simulator/board.h>
#include <bb3/platform/simulator/loads_file.h>

namespace eez {
namespace simulator {

static const char *LOADS_FILE_PATH = "/simulated_loads.txt";
static const char *LOADS_FILE_TEMP_PATH = "/simulated_loads.txt.tmp";

static const char *SLOT_GROUP_PREFIX = "slot";
static const char *TYPE_PROPERTY = "load";
static const char *CONNECTED_PROPERTY = "connected";

static const size_t MAX_VALUE_LENGTH = 32;

// The lead resistance is the last parameter of every type, one value for all of them.
static bool isLeadResistance(int type, int index) {
    return index == getLoadTypeInfo(type).numParams - 1;
}

static std::string getPropertyName(int type, int index) {
    const LoadTypeInfo &info = getLoadTypeInfo(type);
    const char *paramName = info.params[index].scpiName;
    return isLeadResistance(type, index) ? paramName : std::string(info.scpiName) + "." + paramName;
}

// The name of the option, or the shortest text that gives the same number.
static void valueToText(const LoadParam &param, float value, char *text, size_t textSize) {
    if (param.options) {
        snprintf(text, textSize, "%s", param.options[(int)value]);
        return;
    }
    for (int precision = 6; precision <= 9; precision++) {
        snprintf(text, textSize, "%.*g", precision, value);
        if (strtof(text, nullptr) == value) {
            break;
        }
    }
}

static bool textToValue(const LoadParam &param, const char *text, float &value) {
    if (param.options) {
        for (int i = 0; param.options[i]; i++) {
            if (strcmp(param.options[i], text) == 0) {
                value = (float)i;
                return true;
            }
        }
        return false;
    }
    char *end;
    value = strtof(text, &end);
    return end != text && *end == 0;
}

////////////////////////////////////////////////////////////////////////////////

// false if the value is not valid; an unknown property is skipped
static bool readProperty(profile::ReadContext &ctx, Load &load, int &selectedType) {
    // the value would be read from the next line
    if (ctx.isValueMissing()) {
        return false;
    }

    bool isConnected;
    if (ctx.property(CONNECTED_PROPERTY, isConnected)) {
        if (ctx.result) {
            load.setConnected(isConnected);
        }
        return ctx.result;
    }

    char text[MAX_VALUE_LENGTH + 1];
    if (ctx.property(TYPE_PROPERTY, text, MAX_VALUE_LENGTH)) {
        for (int type = 0; ctx.result && type < NUM_LOAD_TYPES; type++) {
            if (strcmp(getLoadTypeInfo(type).scpiName, text) == 0) {
                selectedType = type;
                return true;
            }
        }
        return false;
    }

    for (int type = 0; type < NUM_LOAD_TYPES; type++) {
        const LoadTypeInfo &info = getLoadTypeInfo(type);
        for (int i = 0; i < info.numParams; i++) {
            if (ctx.property(getPropertyName(type, i).c_str(), text, MAX_VALUE_LENGTH)) {
                float value;
                return ctx.result && textToValue(info.params[i], text, value) && load.setParam(type, i, value);
            }
        }
    }

    return true;
}

void readLoadsFile() {
    storage::File file;
    if (!file.open(LOADS_FILE_PATH, storage::File::MODE_READ)) {
        return;
    }

    Load loads[NUM_SLOTS];
    int selectedTypes[NUM_SLOTS];
    for (int i = 0; i < NUM_SLOTS; i++) {
        selectedTypes[i] = loads[i].getType();
    }

    profile::ReadContext ctx(file);
    while (ctx.nextProperty()) {
        int slotNumber;
        if (ctx.matchGroup(SLOT_GROUP_PREFIX, slotNumber) && slotNumber >= 1 && slotNumber <= NUM_SLOTS &&
            !readProperty(ctx, loads[slotNumber - 1], selectedTypes[slotNumber - 1])) {
            debug_log::report("error", "system", -1, "%s: invalid value of %s/%s, the default is used", LOADS_FILE_PATH, ctx.getGroupName(), ctx.getPropertyName());
            ctx.result = true;
        }
        ctx.skipLine();
    }
    file.close();

    for (int i = 0; i < NUM_SLOTS; i++) {
        // the load starts from its initial state, with the parameters read above
        loads[i].setType(selectedTypes[i]);
        board::setLoad(i, loads[i]);
    }
}

////////////////////////////////////////////////////////////////////////////////

static bool writeParam(profile::WriteContext &ctx, const Load &load, int type, int index) {
    const LoadParam &param = getLoadTypeInfo(type).params[index];
    float value = load.getParam(type, index);
    if (value == param.def) {
        return true;
    }
    char text[MAX_VALUE_LENGTH + 1];
    valueToText(param, value, text, sizeof(text));
    return ctx.property(getPropertyName(type, index).c_str(), text);
}

static bool writeLoad(profile::WriteContext &ctx, const Load &load) {
    if (!ctx.property(TYPE_PROPERTY, getLoadTypeInfo(load.getType()).scpiName) ||
        !ctx.property(CONNECTED_PROPERTY, load.isConnected() ? 1 : 0)) {
        return false;
    }
    for (int type = 0; type < NUM_LOAD_TYPES; type++) {
        for (int i = 0; i < getLoadTypeInfo(type).numParams; i++) {
            // the lead resistance once
            if ((type == 0 || !isLeadResistance(type, i)) && !writeParam(ctx, load, type, i)) {
                return false;
            }
        }
    }
    return true;
}

static bool writeFile(const char *path, const Load loads[NUM_SLOTS]) {
    storage::File file;
    if (!file.open(path, storage::File::MODE_CREATE)) {
        return false;
    }
    profile::WriteContext ctx(file);
    bool result = true;
    for (int i = 0; i < NUM_SLOTS && result; i++) {
        result = ctx.group(SLOT_GROUP_PREFIX, i + 1) && writeLoad(ctx, loads[i]);
    }
    result = result && ctx.flush();
    return file.close() && result;
}

void writeLoadsFileIfChanged() {
    Load loads[NUM_SLOTS];
    if (!board::takeChangedLoads(loads)) {
        return;
    }

    // the old file stays if the simulator is ended while it writes
    if (!writeFile(LOADS_FILE_TEMP_PATH, loads)) {
        DebugLogError(debug_log::LEVEL_BASIC, "system", "cannot write %s", LOADS_FILE_TEMP_PATH);
        return;
    }
    std::error_code ec;
    std::filesystem::rename(storage::getRealPath(LOADS_FILE_TEMP_PATH), storage::getRealPath(LOADS_FILE_PATH), ec);
    if (ec) {
        DebugLogError(debug_log::LEVEL_BASIC, "system", "cannot rename %s to %s: %s", LOADS_FILE_TEMP_PATH, LOADS_FILE_PATH, ec.message().c_str());
    }
}

} // namespace simulator
} // namespace eez

#endif
