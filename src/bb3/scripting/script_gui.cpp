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

#include <math.h>
#include <string.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#include <eez/core/alloc.h>
#include <eez/core/assets.h>
#include <eez/core/util.h>
#include <eez/flow/flow.h>
#include <eez/flow/private.h>
#include <eez/gui/gui.h>
#include <eez/gui/thread.h>

#include <bb3/assets.h>
#include <bb3/gui/app_context.h>
#include <bb3/scpi/scpi.h>

#include <bb3/scripting/plugin_script.h>
#include <bb3/scripting/script_gui.h>

namespace eez {
namespace scripting {

using namespace gui;

////////////////////////////////////////////////////////////////////////////////
// The script metadata (Assets::metadata of a BB3+ Script project), written by
// EEZ Studio (features/bb3-script, writeBB3ScriptMetadata)

static const uint8_t ASSETS_TYPE_BB3_SCRIPT = 9;

// EEZ Studio BB3_SCRIPT_METADATA_VERSION, checked for equality
static const uint16_t BB3_SCRIPT_METADATA_VERSION = 1;

static const uint8_t BB3_SCRIPT_VARIABLE_FLAG_NATIVE = 1;
static const uint8_t BB3_SCRIPT_VARIABLE_FLAG_HAS_MIN = 2;
static const uint8_t BB3_SCRIPT_VARIABLE_FLAG_HAS_MAX = 4;
static const uint8_t BB3_SCRIPT_VARIABLE_FLAG_ENUM = 8;

struct ScriptEnumMember {
    int32_t value;
    AssetsPtr<const char> name;
};

struct ScriptVariableMetadata {
    uint16_t valueType;
    uint8_t flags;
    uint8_t unit;
    float resolution;
    float min;
    float max;
    AssetsPtr<const char> label;
    ListOfAssetsPtr<ScriptEnumMember> enumMembers;
};

// one variable per entry of Assets::variableNames, in the same order: the
// widgets use the data id -(index + 1)
struct ScriptMetadata {
    uint16_t version;
    // the last ones of actionNames; a flow calls one by its index among them
    uint16_t numNativeActions;
    ListOfAssetsPtr<ScriptVariableMetadata> variables;
    // page id = index + 1
    ListOfAssetsPtr<const char> pageNames;
};

////////////////////////////////////////////////////////////////////////////////

// a value of the store; plain data, shared by the thread of the script and
// the GUI thread under the mutex of the GUI
struct GuiValue {
    bb3_script_value_type_t type = BB3_SCRIPT_VALUE_NONE;
    bool boolean = false;
    int64_t integer = 0;
    double number = 0;
    std::string string;

    bool operator==(const GuiValue &other) const {
        return type == other.type && boolean == other.boolean && integer == other.integer && number == other.number &&
               string == other.string;
    }
};

struct GuiEvent {
    bb3_script_event_type_t type;
    std::string name;
    GuiValue value;
};

// the events that wait for the script, at most (the oldest go)
static const size_t MAX_EVENTS = 1000;

// how long gui_open waits until the GUI thread has shown the GUI
static const uint32_t OPEN_WAIT_MS = 1000;

struct ScriptGui {
    std::mutex mutex;

    // the open GUI, nullptr if none
    Assets *assets = nullptr;
    const ScriptMetadata *metadata = nullptr;
    // per variable of the metadata
    std::vector<GuiValue> values;

    // for the GUI thread: the page to show (page id of the assets, 0: none)
    // and the assets of the closed GUIs to retire
    int pageToShow = 0;
    std::vector<Assets *> assetsToRetire;

    // the GUI thread has shown a page of the GUI (the external page id)
    bool shown = false;
    int shownPageId = 0;
    std::condition_variable shownCondition;

    std::deque<GuiEvent> events;
    std::condition_variable eventCondition;

    // the strings given to the plugin, valid until the next call
    std::string eventName;
    std::string eventString;
    std::string getString;
};

static ScriptGui g_guis[MAX_PLUGIN_SCRIPTS];

////////////////////////////////////////////////////////////////////////////////
// Helpers, with the mutex locked

static const ScriptMetadata *getMetadata(Assets *assets) {
    return static_cast<const ScriptMetadata *>(static_cast<void *>(assets->metadata));
}

static int findVariable(ScriptGui &gui, const char *name) {
    for (uint32_t i = 0; i < gui.assets->variableNames.count; i++) {
        auto variableName = gui.assets->variableNames[i];
        if (variableName && strcmp(variableName, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static int findPage(ScriptGui &gui, const char *name) {
    for (uint32_t i = 0; i < gui.metadata->pageNames.count; i++) {
        auto pageName = gui.metadata->pageNames[i];
        if (pageName && strcmp(pageName, name) == 0) {
            return (int)i + 1;
        }
    }
    return 0;
}

static bool isFloatType(uint16_t valueType) {
    return valueType == VALUE_TYPE_FLOAT || valueType == VALUE_TYPE_DOUBLE;
}

static const ScriptEnumMember *findEnumMember(const ScriptVariableMetadata *variable, int64_t value) {
    for (uint32_t i = 0; i < variable->enumMembers.count; i++) {
        auto member = variable->enumMembers[i];
        if (member && member->value == value) {
            return member;
        }
    }
    return nullptr;
}

static GuiValue initialValue(const ScriptVariableMetadata *variable) {
    GuiValue value;
    if (variable->valueType == VALUE_TYPE_BOOLEAN) {
        value.type = BB3_SCRIPT_VALUE_BOOLEAN;
    } else if (variable->valueType == VALUE_TYPE_INT32) {
        value.type = BB3_SCRIPT_VALUE_INTEGER;
        if ((variable->flags & BB3_SCRIPT_VARIABLE_FLAG_ENUM) && variable->enumMembers.count > 0) {
            value.integer = variable->enumMembers[0]->value;
        }
    } else if (isFloatType(variable->valueType)) {
        value.type = BB3_SCRIPT_VALUE_NUMBER;
    } else if (variable->valueType == VALUE_TYPE_STRING_ASSET) {
        value.type = BB3_SCRIPT_VALUE_STRING;
    }
    return value;
}

// the value of the script converted to the type of the variable
static int fromScriptValue(const ScriptVariableMetadata *variable, const bb3_script_value_t &in, GuiValue &out) {
    out = initialValue(variable);

    double number;
    if (in.type == BB3_SCRIPT_VALUE_BOOLEAN) {
        number = in.boolean ? 1 : 0;
    } else if (in.type == BB3_SCRIPT_VALUE_INTEGER) {
        number = (double)in.integer;
    } else if (in.type == BB3_SCRIPT_VALUE_NUMBER) {
        number = in.number;
    } else if (in.type == BB3_SCRIPT_VALUE_STRING) {
        if (out.type == BB3_SCRIPT_VALUE_STRING) {
            out.string = in.string ? in.string : "";
            return 0;
        }
        // an enum member by its name
        if (variable->flags & BB3_SCRIPT_VARIABLE_FLAG_ENUM) {
            for (uint32_t i = 0; i < variable->enumMembers.count; i++) {
                auto member = variable->enumMembers[i];
                if (member && in.string && strcmp(member->name, in.string) == 0) {
                    out.integer = member->value;
                    return 0;
                }
            }
            return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
        }
        return SCPI_ERROR_DATA_TYPE_ERROR;
    } else {
        return SCPI_ERROR_DATA_TYPE_ERROR;
    }

    if (out.type == BB3_SCRIPT_VALUE_BOOLEAN) {
        out.boolean = number != 0;
    } else if (out.type == BB3_SCRIPT_VALUE_INTEGER) {
        if (!isfinite(number)) {
            return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
        }
        out.integer = (int64_t)llround(number);
        if ((variable->flags & BB3_SCRIPT_VARIABLE_FLAG_ENUM) && !findEnumMember(variable, out.integer)) {
            return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
        }
    } else if (out.type == BB3_SCRIPT_VALUE_NUMBER) {
        out.number = number;
    } else {
        return SCPI_ERROR_DATA_TYPE_ERROR;
    }
    return 0;
}

static void toScriptValue(const GuiValue &in, std::string &stringStorage, bb3_script_value_t &out) {
    out = bb3_script_value_t();
    out.type = in.type;
    out.boolean = in.boolean ? 1 : 0;
    out.integer = in.integer;
    out.number = in.number;
    if (in.type == BB3_SCRIPT_VALUE_STRING) {
        stringStorage = in.string;
        out.string = stringStorage.c_str();
    }
}

// a number of the variable as the widgets show it: a float with its unit and
// the decimals of its resolution
static Value numberValue(const ScriptVariableMetadata *variable, double number) {
    if (isFloatType(variable->valueType)) {
        uint16_t options = variable->resolution > 0
                               ? FLOAT_OPTIONS_SET_NUM_FIXED_DECIMALS(getPrecisionDecimals(variable->resolution))
                               : 0;
        return Value((float)number, (Unit)variable->unit, options);
    }
    return Value((int)number, VALUE_TYPE_INT32);
}

static Value toEezValue(const ScriptVariableMetadata *variable, const GuiValue &value) {
    switch (value.type) {
    case BB3_SCRIPT_VALUE_BOOLEAN:
        return Value(value.boolean, VALUE_TYPE_BOOLEAN);
    case BB3_SCRIPT_VALUE_INTEGER:
        return Value((int)value.integer, VALUE_TYPE_INT32);
    case BB3_SCRIPT_VALUE_NUMBER:
        return numberValue(variable, value.number);
    case BB3_SCRIPT_VALUE_STRING:
        return Value::makeStringRef(value.string.c_str(), (int)value.string.size(), 0x5c71e0a3);
    default:
        return Value();
    }
}

// the value the user entered, converted to the type of the variable and kept
// in its range; false if it isn't one (an enum value that is no member)
static bool fromEezValue(const ScriptVariableMetadata *variable, const Value &in, GuiValue &out) {
    out = initialValue(variable);
    if (out.type == BB3_SCRIPT_VALUE_BOOLEAN) {
        out.boolean = in.toBool();
        return true;
    }
    if (out.type == BB3_SCRIPT_VALUE_STRING) {
        out.string = in.isString() ? in.getString() : "";
        return true;
    }

    double number = in.toDouble();
    if (!isfinite(number)) {
        return false;
    }
    if ((variable->flags & BB3_SCRIPT_VARIABLE_FLAG_HAS_MIN) && number < variable->min) {
        number = variable->min;
    }
    if ((variable->flags & BB3_SCRIPT_VARIABLE_FLAG_HAS_MAX) && number > variable->max) {
        number = variable->max;
    }

    if (out.type == BB3_SCRIPT_VALUE_INTEGER) {
        out.integer = (int64_t)llround(number);
        return !(variable->flags & BB3_SCRIPT_VARIABLE_FLAG_ENUM) || findEnumMember(variable, out.integer);
    }
    if (variable->resolution > 0) {
        // to a multiple of the resolution, in double: the keypad gives a
        // float (5.51f would be 5.5099997...)
        double factor = pow(10.0, getPrecisionDecimals(variable->resolution));
        double resolution = round(variable->resolution * factor) / factor;
        number = round(round(number / resolution) * resolution * factor) / factor;
    }
    out.number = number;
    return true;
}

static void pushEvent(ScriptGui &gui, GuiEvent &&event) {
    if (gui.events.size() >= MAX_EVENTS) {
        gui.events.pop_front();
    }
    gui.events.push_back(std::move(event));
    gui.eventCondition.notify_all();
}

// the GUI is no longer open; the GUI thread retires its assets
static void closeLocked(ScriptGui &gui) {
    if (gui.assets) {
        gui.assetsToRetire.push_back(gui.assets);
    }
    gui.assets = nullptr;
    gui.metadata = nullptr;
    gui.values.clear();
    gui.pageToShow = 0;
    gui.shown = false;
    gui.shownPageId = 0;
    gui.shownCondition.notify_all();
}

// the file into data, its size in size (data is longer: whole 32-bit words,
// the assets data is read as words)
static int readFile(const char *path, std::vector<uint8_t> &data, size_t &size) {
    std::error_code error;
    std::filesystem::path filePath = std::filesystem::u8path(path);
    if (!std::filesystem::is_regular_file(filePath, error)) {
        return SCPI_ERROR_FILE_NAME_NOT_FOUND;
    }
    std::ifstream file(filePath, std::ios::binary);
    if (!file) {
        return SCPI_ERROR_FILE_NAME_NOT_FOUND;
    }
    data.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (file.bad()) {
        return SCPI_ERROR_MASS_STORAGE_ERROR;
    }
    size = data.size();
    data.resize((size + 3) / 4 * 4);
    return 0;
}

////////////////////////////////////////////////////////////////////////////////
// The host functions

int scriptGuiOpen(uint32_t index, const char *resPath) {
    if (index >= MAX_PLUGIN_SCRIPTS) {
        return SCPI_ERROR_EXECUTION_ERROR;
    }
    ScriptGui &gui = g_guis[index];

    std::vector<uint8_t> data;
    size_t size = 0;
    int err = readFile(resPath, data, size);
    if (err) {
        return err;
    }
    if (size <= sizeof(Header)) {
        return SCPI_ERROR_SCRIPT_GUI_INVALID;
    }

    err = 0;
    Assets *assets = loadExternalAssets(data.data(), (uint32_t)size, &err);
    if (!assets) {
        return err ? err : SCPI_ERROR_SCRIPT_GUI_INVALID;
    }

    const ScriptMetadata *metadata = nullptr;
    if (assets->assetsType == ASSETS_TYPE_BB3_SCRIPT && static_cast<void *>(assets->metadata)) {
        metadata = getMetadata(assets);
    }
    if (!metadata || metadata->version != BB3_SCRIPT_METADATA_VERSION ||
        metadata->variables.count != assets->variableNames.count || assets->pages.count == 0 || !assets->pages[0]) {
        free(assets);
        return SCPI_ERROR_SCRIPT_GUI_INVALID;
    }

    {
        std::lock_guard<std::mutex> lock(gui.mutex);
        closeLocked(gui);
        gui.assets = assets;
        gui.metadata = metadata;
        gui.values.clear();
        for (uint32_t i = 0; i < metadata->variables.count; i++) {
            gui.values.push_back(initialValue(metadata->variables[i]));
        }
        gui.pageToShow = 1;
    }
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_SCRIPT_GUI, index);

    std::unique_lock<std::mutex> lock(gui.mutex);
    gui.shownCondition.wait_for(lock, std::chrono::milliseconds(OPEN_WAIT_MS), [&gui, assets] {
        return gui.shown || gui.assets != assets;
    });
    return 0;
}

int scriptGuiSet(uint32_t index, const char *name, const bb3_script_value_t *value) {
    if (index >= MAX_PLUGIN_SCRIPTS) {
        return SCPI_ERROR_EXECUTION_ERROR;
    }
    ScriptGui &gui = g_guis[index];
    std::lock_guard<std::mutex> lock(gui.mutex);
    if (!gui.assets) {
        return SCPI_ERROR_SCRIPT_GUI_NOT_OPEN;
    }
    int variableIndex = findVariable(gui, name);
    if (variableIndex < 0 || !(gui.metadata->variables[variableIndex]->flags & BB3_SCRIPT_VARIABLE_FLAG_NATIVE)) {
        return SCPI_ERROR_SCRIPT_GUI_UNKNOWN_NAME;
    }
    GuiValue newValue;
    int err = fromScriptValue(gui.metadata->variables[variableIndex], *value, newValue);
    if (err) {
        return err;
    }
    gui.values[variableIndex] = std::move(newValue);
    return 0;
}

int scriptGuiGet(uint32_t index, const char *name, bb3_script_value_t *value) {
    if (index >= MAX_PLUGIN_SCRIPTS) {
        return SCPI_ERROR_EXECUTION_ERROR;
    }
    ScriptGui &gui = g_guis[index];
    std::lock_guard<std::mutex> lock(gui.mutex);
    if (!gui.assets) {
        return SCPI_ERROR_SCRIPT_GUI_NOT_OPEN;
    }
    int variableIndex = findVariable(gui, name);
    if (variableIndex < 0 || !(gui.metadata->variables[variableIndex]->flags & BB3_SCRIPT_VARIABLE_FLAG_NATIVE)) {
        return SCPI_ERROR_SCRIPT_GUI_UNKNOWN_NAME;
    }
    toScriptValue(gui.values[variableIndex], gui.getString, *value);
    return 0;
}

int scriptGuiShowPage(uint32_t index, const char *pageName) {
    if (index >= MAX_PLUGIN_SCRIPTS) {
        return SCPI_ERROR_EXECUTION_ERROR;
    }
    ScriptGui &gui = g_guis[index];
    {
        std::lock_guard<std::mutex> lock(gui.mutex);
        if (!gui.assets) {
            return SCPI_ERROR_SCRIPT_GUI_NOT_OPEN;
        }
        int pageId = findPage(gui, pageName);
        if (!pageId) {
            return SCPI_ERROR_SCRIPT_GUI_UNKNOWN_NAME;
        }
        gui.pageToShow = pageId;
    }
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_SCRIPT_GUI, index);
    return 0;
}

void scriptGuiClose(uint32_t index) {
    if (index >= MAX_PLUGIN_SCRIPTS) {
        return;
    }
    ScriptGui &gui = g_guis[index];
    {
        std::lock_guard<std::mutex> lock(gui.mutex);
        if (!gui.assets) {
            return;
        }
        closeLocked(gui);
    }
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_SCRIPT_GUI, index);
}

int scriptGuiWaitEvent(uint32_t index, bb3_script_event_t *event, uint32_t timeoutMs) {
    if (index >= MAX_PLUGIN_SCRIPTS) {
        return 0;
    }
    ScriptGui &gui = g_guis[index];
    std::unique_lock<std::mutex> lock(gui.mutex);
    if (!gui.eventCondition.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&gui] { return !gui.events.empty(); })) {
        return 0;
    }
    GuiEvent guiEvent = std::move(gui.events.front());
    gui.events.pop_front();

    *event = bb3_script_event_t();
    event->type = guiEvent.type;
    gui.eventName = guiEvent.name;
    event->name = gui.eventName.c_str();
    toScriptValue(guiEvent.value, gui.eventString, event->value);
    return 1;
}

void scriptGuiReset(uint32_t index) {
    if (index >= MAX_PLUGIN_SCRIPTS) {
        return;
    }
    ScriptGui &gui = g_guis[index];
    bool closed;
    {
        std::lock_guard<std::mutex> lock(gui.mutex);
        closed = gui.assets != nullptr;
        closeLocked(gui);
        gui.events.clear();
    }
    if (closed) {
        sendMessageToGuiThread(GUI_QUEUE_MESSAGE_SCRIPT_GUI, index);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The GUI thread

void onScriptGuiMessage(uint32_t index) {
    if (index >= MAX_PLUGIN_SCRIPTS) {
        return;
    }
    ScriptGui &gui = g_guis[index];

    std::vector<Assets *> assetsToRetire;
    Assets *assets;
    int pageToShow;
    int shownPageId;
    {
        std::lock_guard<std::mutex> lock(gui.mutex);
        assetsToRetire.swap(gui.assetsToRetire);
        assets = gui.assets;
        pageToShow = gui.pageToShow;
        gui.pageToShow = 0;
        shownPageId = gui.shownPageId;
    }

    // the closed GUIs: their pages go from the page stack, the assets are
    // freed when no flow state uses them
    for (auto retiredAssets : assetsToRetire) {
        retireExternalAssets(retiredAssets);
    }
    if (!assetsToRetire.empty()) {
        freeRetiredScriptAssets();
    }

    if (assets && pageToShow) {
        // the flow of the GUI (if it has one) runs while the GUI is open
        if (!shownPageId) {
            flow::start(assets);
        }

        int pageId = getExternalAssetsPageId(assets, pageToShow);
        if (pageId != EEZ_PAGE_ID_NONE) {
            // another page of the GUI takes the place of the shown one
            if (shownPageId && getActivePageId() == shownPageId) {
                replacePage(pageId);
            } else {
                if (shownPageId && isPageOnStack(shownPageId)) {
                    removePageFromStack(shownPageId);
                }
                pushPage(pageId);
            }

            std::lock_guard<std::mutex> lock(gui.mutex);
            if (gui.assets == assets) {
                gui.shown = true;
                gui.shownPageId = pageId;
                gui.shownCondition.notify_all();
            }
        }
    }
}

void scriptGuiTick() {
    for (uint32_t index = 0; index < MAX_PLUGIN_SCRIPTS; index++) {
        ScriptGui &gui = g_guis[index];

        Assets *assets;
        {
            std::lock_guard<std::mutex> lock(gui.mutex);
            if (!gui.shown || gui.pageToShow) {
                continue;
            }
            assets = gui.assets;
        }

        if (!g_deviceAppContext.isExternalPageOnStack(assets)) {
            // the user (or BB3+) took the pages of the GUI off the stack
            {
                std::lock_guard<std::mutex> lock(gui.mutex);
                if (gui.assets != assets || !gui.shown) {
                    continue;
                }
                closeLocked(gui);
                GuiEvent event;
                event.type = BB3_SCRIPT_EVENT_CLOSED;
                pushEvent(gui, std::move(event));
            }
            onScriptGuiMessage(index);
        }
    }
}

bool scriptGuiDataOperation(int16_t dataId, DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    // a widget of a page with flow has the data items of the flow; a native
    // variable in an expression of the flow comes without the flow state
    Assets *assets = widgetCursor.assets;
    if (!assets || !assets->external || dataId >= 0 || widgetCursor.flowState) {
        return false;
    }

    for (auto &gui : g_guis) {
        std::lock_guard<std::mutex> lock(gui.mutex);
        if (gui.assets != assets) {
            continue;
        }

        uint32_t variableIndex = (uint32_t)(-dataId - 1);
        if (variableIndex >= gui.metadata->variables.count) {
            return true;
        }
        auto variable = gui.metadata->variables[variableIndex];
        auto &stored = gui.values[variableIndex];

        if (operation == DATA_OPERATION_GET || operation == DATA_OPERATION_GET_EDIT_VALUE || operation == DATA_OPERATION_GET_VALUE) {
            value = toEezValue(variable, stored);
        } else if (operation == DATA_OPERATION_SET) {
            GuiValue newValue;
            if (fromEezValue(variable, value, newValue)) {
                stored = newValue;
                GuiEvent event;
                event.type = BB3_SCRIPT_EVENT_CHANGE;
                event.name = gui.assets->variableNames[variableIndex];
                event.value = std::move(newValue);
                pushEvent(gui, std::move(event));
            }
        } else if (operation == DATA_OPERATION_GET_MIN) {
            if (variable->flags & BB3_SCRIPT_VARIABLE_FLAG_HAS_MIN) {
                value = numberValue(variable, variable->min);
            }
        } else if (operation == DATA_OPERATION_GET_MAX) {
            if (variable->flags & BB3_SCRIPT_VARIABLE_FLAG_HAS_MAX) {
                value = numberValue(variable, variable->max);
            }
        } else if (operation == DATA_OPERATION_GET_UNIT) {
            value = isFloatType(variable->valueType) ? (Unit)variable->unit : UNIT_UNKNOWN;
        } else if (operation == DATA_OPERATION_GET_PRECISION) {
            if (isFloatType(variable->valueType) && variable->resolution > 0) {
                value = Value(variable->resolution, (Unit)variable->unit);
            }
        } else if (operation == DATA_OPERATION_GET_NAME || operation == DATA_OPERATION_GET_LABEL) {
            const char *label = variable->label;
            value = label && *label ? label : gui.assets->variableNames[variableIndex];
        }
        return true;
    }

    return false;
}

bool scriptGuiExecuteAction(const WidgetCursor &widgetCursor, int16_t actionId) {
    // the actions of a page with flow are the actions of the flow
    // (scriptGuiExecuteNativeAction)
    Assets *assets = widgetCursor.assets;
    if (!assets || !assets->external || actionId >= 0 || widgetCursor.flowState) {
        return false;
    }

    for (auto &gui : g_guis) {
        std::lock_guard<std::mutex> lock(gui.mutex);
        if (gui.assets != assets) {
            continue;
        }
        uint32_t actionIndex = (uint32_t)(-actionId - 1);
        if (actionIndex < gui.assets->actionNames.count) {
            GuiEvent event;
            event.type = BB3_SCRIPT_EVENT_ACTION;
            event.name = gui.assets->actionNames[actionIndex];
            pushEvent(gui, std::move(event));
        }
        return true;
    }

    return false;
}

bool scriptGuiExecuteNativeAction(flow::FlowState *flowState, int nativeActionIndex) {
    Assets *assets = flowState->assets;
    for (auto &gui : g_guis) {
        std::lock_guard<std::mutex> lock(gui.mutex);
        if (gui.assets != assets) {
            continue;
        }
        uint32_t numNativeActions = gui.metadata->numNativeActions;
        uint32_t count = gui.assets->actionNames.count;
        if (nativeActionIndex >= 0 && (uint32_t)nativeActionIndex < numNativeActions && numNativeActions <= count) {
            GuiEvent event;
            event.type = BB3_SCRIPT_EVENT_ACTION;
            event.name = gui.assets->actionNames[count - numNativeActions + nativeActionIndex];
            pushEvent(gui, std::move(event));
        }
        return true;
    }
    return false;
}

} // namespace scripting
} // namespace eez
