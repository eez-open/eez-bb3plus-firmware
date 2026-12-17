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
#include <stdio.h>
#include <stdlib.h>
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
#include <bb3/gui/document.h>
#include <bb3/gui/keypad.h>
#include <bb3/gui/scripts_page.h>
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
    uint32_t request = 0;
};

enum DialogKind { DIALOG_NONE, DIALOG_CONFIRM, DIALOG_SELECT, DIALOG_NUMBER, DIALOG_INTEGER, DIALOG_TEXT };

// The dialog a script asked for: the thread of the script fills it (while
// it is DIALOG_NONE), the GUI thread shows it, answers it and clears it.
struct ScriptDialog {
    DialogKind kind = DIALOG_NONE;
    uint32_t request = 0;
    // the question of confirm, the label of the keypads
    std::string text;
    std::vector<std::string> options;
    int defaultIndex = 0;
    Unit unit = UNIT_UNKNOWN;
    double min = 0;
    double max = 0;
    double value = 0;
    uint32_t minChars = 0;
    uint32_t maxChars = 0;
    std::string textValue;

    // the GUI thread has shown it: the page, and whether the page has been
    // on the stack yet (a yes/no question waits while a message is shown)
    bool shown = false;
    int pageId = 0;
    bool seen = false;
};

struct GuiToast {
    bb3_script_message_type_t type;
    std::string text;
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

    // the user has sent the shown GUI to the background (a front panel button,
    // a page swipe): its pages are off the page stack or on a stack that is
    // not shown while the script runs on, shownPageId is the page to show
    // again
    bool hidden = false;

    std::deque<GuiEvent> events;
    std::condition_variable eventCondition;

    ScriptDialog dialog;
    // the dialog is to close without an answer (the end of the script)
    bool closeDialog = false;
    int dialogPageToClose = 0;
    std::vector<GuiToast> toasts;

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

// the float of a keypad as the double the user typed (5.51f is
// 5.5099997...): its shortest decimal form
static double floatToDouble(float value) {
    char text[32];
    snprintf(text, sizeof(text), "%.7g", value);
    return strtod(text, nullptr);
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

    double number = in.getType() == VALUE_TYPE_FLOAT ? floatToDouble(in.getFloat()) : in.toDouble();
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
    gui.hidden = false;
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
    event->request = guiEvent.request;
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
        closed = gui.assets != nullptr || gui.dialog.kind != DIALOG_NONE;
        closeLocked(gui);
        // the open dialog closes without an answer
        if (gui.dialog.kind != DIALOG_NONE) {
            if (gui.dialog.shown) {
                gui.closeDialog = true;
                gui.dialogPageToClose = gui.dialog.pageId;
            }
            gui.dialog = ScriptDialog();
        }
        gui.toasts.clear();
        gui.events.clear();
    }
    if (closed) {
        sendMessageToGuiThread(GUI_QUEUE_MESSAGE_SCRIPT_GUI, index);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The GUI thread

static void showDialogs(uint32_t index);

void onScriptGuiMessage(uint32_t index) {
    if (index >= MAX_PLUGIN_SCRIPTS) {
        return;
    }
    ScriptGui &gui = g_guis[index];

    showDialogs(index);

    std::vector<Assets *> assetsToRetire;
    Assets *assets;
    int pageToShow;
    int shownPageId;
    bool hidden;
    {
        std::lock_guard<std::mutex> lock(gui.mutex);
        assetsToRetire.swap(gui.assetsToRetire);
        assets = gui.assets;
        pageToShow = gui.pageToShow;
        gui.pageToShow = 0;
        shownPageId = gui.shownPageId;
        hidden = gui.hidden;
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
        if (pageId != EEZ_PAGE_ID_NONE && hidden) {
            // the page shown when the user shows the GUI again
            std::lock_guard<std::mutex> lock(gui.mutex);
            if (gui.assets == assets) {
                gui.shownPageId = pageId;
            }
        } else if (pageId != EEZ_PAGE_ID_NONE) {
            // another page of the GUI takes the place of the shown one
            if (shownPageId && getActivePageId() == shownPageId) {
                g_deviceAppContext.replacePage(pageId);
            } else {
                if (shownPageId && isPageOnStack(shownPageId)) {
                    removePageFromStack(shownPageId);
                }
                pushPage(pageId, PAGE_ANIMATION_NONE);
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

static void tickDialog(ScriptGui &gui);

void scriptGuiTick() {
    for (uint32_t index = 0; index < MAX_PLUGIN_SCRIPTS; index++) {
        ScriptGui &gui = g_guis[index];

        tickDialog(gui);

        Assets *assets;
        {
            std::lock_guard<std::mutex> lock(gui.mutex);
            if (!gui.shown || gui.pageToShow || gui.hidden) {
                continue;
            }
            assets = gui.assets;
        }

        if (!g_deviceAppContext.isExternalPageOnStack(assets)) {
            // the user (or BB3+) took the pages of the GUI off the stack, not
            // with scriptGuiHide
            {
                std::lock_guard<std::mutex> lock(gui.mutex);
                if (gui.assets != assets || !gui.shown || gui.hidden) {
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

// the shown GUI the page is of, hidden or not, nullptr if none (mutex not
// locked)
static ScriptGui *getGuiOfPage(int pageId, bool hidden) {
    if (pageId >= 0) {
        return nullptr;
    }
    Assets *assets = nullptr;
    resolveExternalPageHook(pageId, &assets);
    if (!assets) {
        return nullptr;
    }
    for (auto &gui : g_guis) {
        std::lock_guard<std::mutex> lock(gui.mutex);
        if (gui.assets == assets && gui.shown && gui.hidden == hidden) {
            return &gui;
        }
    }
    return nullptr;
}

bool scriptGuiIsActive() {
    return getGuiOfPage(getActivePageId(), false) != nullptr;
}

bool scriptGuiIsOnStack() {
    for (auto &gui : g_guis) {
        Assets *assets;
        {
            std::lock_guard<std::mutex> lock(gui.mutex);
            if (!gui.assets || !gui.shown || gui.hidden) {
                continue;
            }
            assets = gui.assets;
        }
        if (g_deviceAppContext.isExternalPageOnStack(assets)) {
            return true;
        }
    }
    return false;
}

bool scriptGuiHide(int pageId) {
    ScriptGui *gui = getGuiOfPage(pageId, false);
    if (!gui) {
        return false;
    }
    std::lock_guard<std::mutex> lock(gui->mutex);
    gui->hidden = true;
    return true;
}

bool scriptGuiUnhide(int pageId) {
    ScriptGui *gui = getGuiOfPage(pageId, true);
    if (!gui) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(gui->mutex);
        gui->hidden = false;
        int lastShownPageId = gui->shownPageId;
        gui->shownPageId = pageId;
        if (lastShownPageId == pageId || gui->pageToShow) {
            return true;
        }
        // the script showed another page while it was hidden: it takes the
        // place of the page on the stack
        gui->pageToShow = -lastShownPageId & 0xFFFF;
    }
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_SCRIPT_GUI, (uint32_t)(gui - g_guis));
    return true;
}

bool scriptGuiIsHiddenPage(int pageId) {
    return getGuiOfPage(pageId, true) != nullptr;
}

bool scriptGuiHasHidden() {
    for (auto &gui : g_guis) {
        std::lock_guard<std::mutex> lock(gui.mutex);
        if (gui.assets && gui.hidden) {
            return true;
        }
    }
    return false;
}

bool scriptGuiShowHidden() {
    for (auto &gui : g_guis) {
        Assets *assets;
        {
            std::lock_guard<std::mutex> lock(gui.mutex);
            if (!gui.assets || !gui.hidden) {
                continue;
            }
            assets = gui.assets;
        }
        // the pages left on another stack, still hidden: no closed event
        g_deviceAppContext.closeHiddenExternalPages(assets);
        int pageId;
        {
            std::lock_guard<std::mutex> lock(gui.mutex);
            gui.hidden = false;
            pageId = gui.shownPageId;
        }
        scripts_page::pushBeforeScriptGui();
        pushPage(pageId, PAGE_ANIMATION_NONE);
        return true;
    }
    return false;
}

void scriptGuiShowAgainByFlow(Assets *assets) {
    for (auto &gui : g_guis) {
        {
            std::lock_guard<std::mutex> lock(gui.mutex);
            if (gui.assets != assets || !gui.hidden) {
                continue;
            }
        }
        // the pages left on another stack, still hidden: no closed event
        g_deviceAppContext.closeHiddenExternalPages(assets);
        std::lock_guard<std::mutex> lock(gui.mutex);
        if (gui.assets == assets) {
            gui.hidden = false;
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

////////////////////////////////////////////////////////////////////////////////
// The dialogs

// the thread of the script: a dialog to show
static int requestDialog(uint32_t index, ScriptDialog &&dialog) {
    if (index >= MAX_PLUGIN_SCRIPTS) {
        return SCPI_ERROR_EXECUTION_ERROR;
    }
    ScriptGui &gui = g_guis[index];
    {
        std::lock_guard<std::mutex> lock(gui.mutex);
        if (gui.dialog.kind != DIALOG_NONE) {
            return SCPI_ERROR_SCRIPT_GUI_DIALOG_OPEN;
        }
        gui.dialog = std::move(dialog);
    }
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_SCRIPT_GUI, index);
    return 0;
}

void scriptGuiMessage(uint32_t index, bb3_script_message_type_t type, const char *text) {
    if (index >= MAX_PLUGIN_SCRIPTS) {
        return;
    }
    ScriptGui &gui = g_guis[index];
    {
        std::lock_guard<std::mutex> lock(gui.mutex);
        gui.toasts.push_back(GuiToast{ type, text ? text : "" });
    }
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_SCRIPT_GUI, index);
}

int scriptGuiConfirm(uint32_t index, uint32_t request, const char *text) {
    ScriptDialog dialog;
    dialog.kind = DIALOG_CONFIRM;
    dialog.request = request;
    dialog.text = text ? text : "";
    return requestDialog(index, std::move(dialog));
}

int scriptGuiSelect(uint32_t index, uint32_t request, const char *const *options, uint32_t count, int32_t defaultIndex) {
    if (count == 0 || defaultIndex < 0 || (uint32_t)defaultIndex >= count) {
        return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }
    ScriptDialog dialog;
    dialog.kind = DIALOG_SELECT;
    dialog.request = request;
    for (uint32_t i = 0; i < count; i++) {
        dialog.options.push_back(options[i] ? options[i] : "");
    }
    dialog.defaultIndex = defaultIndex;
    return requestDialog(index, std::move(dialog));
}

int scriptGuiInputNumber(uint32_t index, uint32_t request, const char *label, const char *unit, double min, double max, double value) {
    if (!(min <= max)) {
        return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }
    ScriptDialog dialog;
    dialog.kind = DIALOG_NUMBER;
    dialog.request = request;
    dialog.text = label ? label : "";
    dialog.unit = unit && *unit ? getUnitFromName(unit) : UNIT_UNKNOWN;
    dialog.min = min;
    dialog.max = max;
    dialog.value = value;
    return requestDialog(index, std::move(dialog));
}

int scriptGuiInputInteger(uint32_t index, uint32_t request, const char *label, int64_t min, int64_t max, int64_t value) {
    if (min > max) {
        return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }
    ScriptDialog dialog;
    dialog.kind = DIALOG_INTEGER;
    dialog.request = request;
    dialog.text = label ? label : "";
    dialog.min = (double)min;
    dialog.max = (double)max;
    dialog.value = (double)value;
    return requestDialog(index, std::move(dialog));
}

int scriptGuiInputText(uint32_t index, uint32_t request, const char *label, uint32_t minChars, uint32_t maxChars, const char *value) {
    if (minChars > maxChars) {
        return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }
    ScriptDialog dialog;
    dialog.kind = DIALOG_TEXT;
    dialog.request = request;
    dialog.text = label ? label : "";
    // the text keypad shows the label before the text, BB3+ labels end with
    // ": "
    if (!dialog.text.empty() && dialog.text.back() != ' ') {
        dialog.text += dialog.text.back() == ':' ? " " : ": ";
    }
    dialog.minChars = minChars;
    dialog.maxChars = maxChars;
    dialog.textValue = value ? value : "";
    return requestDialog(index, std::move(dialog));
}

// GUI thread: the script whose dialog is shown (BB3+ shows one at a time)
static uint32_t g_dialogOwner;

// GUI thread: the answer of the shown dialog (type NONE: canceled)
static void answerDialog(GuiValue &&value) {
    if (g_dialogOwner >= MAX_PLUGIN_SCRIPTS) {
        return;
    }
    ScriptGui &gui = g_guis[g_dialogOwner];
    std::lock_guard<std::mutex> lock(gui.mutex);
    if (gui.dialog.kind == DIALOG_NONE || !gui.dialog.shown) {
        return;
    }
    GuiEvent event;
    event.type = BB3_SCRIPT_EVENT_DIALOG_RESULT;
    event.request = gui.dialog.request;
    event.value = std::move(value);
    gui.dialog = ScriptDialog();
    pushEvent(gui, std::move(event));
}

static void onConfirm(bool yes) {
    GuiValue value;
    value.type = BB3_SCRIPT_VALUE_BOOLEAN;
    value.boolean = yes;
    answerDialog(std::move(value));
}

// (the yes/no actions pop the page)
static void onConfirmYes() {
    onConfirm(true);
}

static void onConfirmNo() {
    onConfirm(false);
}

static void onDialogCancel() {
    answerDialog(GuiValue());
}

static void onKeypadCancel() {
    popPage();
    answerDialog(GuiValue());
}

static void onSelectOption(uint16_t value) {
    popPage();
    GuiValue result;
    result.type = BB3_SCRIPT_VALUE_INTEGER;
    result.integer = value - 1;
    answerDialog(std::move(result));
}

static void onNumberOk(float value) {
    popPage();
    GuiValue result;
    result.type = BB3_SCRIPT_VALUE_NUMBER;
    result.number = floatToDouble(value);
    answerDialog(std::move(result));
}

static void onIntegerOk(float value) {
    popPage();
    GuiValue result;
    result.type = BB3_SCRIPT_VALUE_INTEGER;
    result.integer = (int64_t)llround(value);
    answerDialog(std::move(result));
}

static void onTextOk(char *text) {
    popPage();
    GuiValue result;
    result.type = BB3_SCRIPT_VALUE_STRING;
    result.string = text ? text : "";
    answerDialog(std::move(result));
}

// the options of the shown selection (cursor: the index of the option)
static void selectOptions(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (g_dialogOwner >= MAX_PLUGIN_SCRIPTS) {
        return;
    }
    ScriptGui &gui = g_guis[g_dialogOwner];
    std::lock_guard<std::mutex> lock(gui.mutex);
    int cursor = widgetCursor.cursor;
    if (gui.dialog.kind != DIALOG_SELECT || cursor < 0 || (size_t)cursor >= gui.dialog.options.size()) {
        return;
    }
    if (operation == DATA_OPERATION_GET_VALUE) {
        value = (uint16_t)(cursor + 1);
    } else if (operation == DATA_OPERATION_GET_LABEL) {
        // the options don't change while the selection is shown
        value = gui.dialog.options[cursor].c_str();
    }
}

static void showDialogs(uint32_t index) {
    ScriptGui &gui = g_guis[index];

    std::vector<GuiToast> toasts;
    int dialogPageToClose = 0;
    ScriptDialog dialog;
    {
        std::lock_guard<std::mutex> lock(gui.mutex);
        toasts.swap(gui.toasts);
        if (gui.closeDialog) {
            gui.closeDialog = false;
            dialogPageToClose = gui.dialogPageToClose;
        }
        if (gui.dialog.kind != DIALOG_NONE && !gui.dialog.shown) {
            // another script's dialog is shown: later
            bool otherShown = false;
            for (uint32_t i = 0; i < MAX_PLUGIN_SCRIPTS; i++) {
                if (i != index && g_guis[i].dialog.shown) {
                    otherShown = true;
                }
            }
            if (!otherShown) {
                dialog = gui.dialog;
            }
        }
    }

    for (auto &toast : toasts) {
        if (toast.type == BB3_SCRIPT_MESSAGE_ERROR) {
            g_deviceAppContext.errorMessage(toast.text.c_str());
        } else {
            g_deviceAppContext.infoMessage(toast.text.c_str());
        }
    }

    if (dialogPageToClose && isPageOnStack(dialogPageToClose)) {
        removePageFromStack(dialogPageToClose);
    }

    if (dialog.kind == DIALOG_NONE) {
        return;
    }

    g_dialogOwner = index;
    int pageId = 0;
    // the strings for the keypads: in gui.dialog, which stays until the
    // answer
    const char *label;
    const char *textValue;
    {
        std::lock_guard<std::mutex> lock(gui.mutex);
        label = gui.dialog.text.empty() ? nullptr : gui.dialog.text.c_str();
        textValue = gui.dialog.textValue.c_str();
    }

    if (dialog.kind == DIALOG_CONFIRM) {
        pageId = PAGE_ID_YES_NO;
        g_deviceAppContext.yesNoDialog(pageId, Value::makeStringRef(dialog.text.c_str(), (int)dialog.text.size(), 0x2c61b70e),
                                       onConfirmYes, onConfirmNo, onDialogCancel);
    } else if (dialog.kind == DIALOG_SELECT) {
        pageId = INTERNAL_PAGE_ID_SELECT_FROM_ENUM;
        // in the middle of the display, not by the widget touched last
        clearFoundWidgetAtDown();
        pushSelectFromEnumPage(selectOptions, (uint16_t)(dialog.defaultIndex + 1), nullptr, onSelectOption);
    } else if (dialog.kind == DIALOG_NUMBER || dialog.kind == DIALOG_INTEGER) {
        bool integer = dialog.kind == DIALOG_INTEGER;
        NumericKeypadOptions options;
        options.editValueUnit = integer ? UNIT_UNKNOWN : dialog.unit;
        options.min = (float)dialog.min;
        options.enableMinButton();
        options.max = (float)dialog.max;
        options.enableMaxButton();
        options.flags.signButtonEnabled = dialog.min < 0;
        options.flags.dotButtonEnabled = !integer;
        startNumericKeypad(&g_deviceAppContext, label, Value((float)dialog.value, options.editValueUnit), options,
                           integer ? onIntegerOk : onNumberOk, nullptr, onKeypadCancel);
        pageId = options.pageId;
    } else if (dialog.kind == DIALOG_TEXT) {
        pageId = PAGE_ID_KEYPAD;
        startTextKeypad(label, textValue, (int)dialog.minChars, (int)dialog.maxChars, false, onTextOk, onKeypadCancel);
    }

    std::lock_guard<std::mutex> lock(gui.mutex);
    if (gui.dialog.kind == dialog.kind && gui.dialog.request == dialog.request) {
        gui.dialog.shown = true;
        gui.dialog.pageId = pageId;
    }
}

// GUI thread: a shown dialog whose page has left the stack without an
// answer (a front panel button, another page) is canceled
static void tickDialog(ScriptGui &gui) {
    int pageId;
    {
        std::lock_guard<std::mutex> lock(gui.mutex);
        if (gui.dialog.kind == DIALOG_NONE || !gui.dialog.shown) {
            return;
        }
        pageId = gui.dialog.pageId;
    }
    bool onStack = isPageOnStack(pageId);

    std::lock_guard<std::mutex> lock(gui.mutex);
    if (gui.dialog.kind == DIALOG_NONE || !gui.dialog.shown || gui.dialog.pageId != pageId) {
        return;
    }
    if (onStack) {
        gui.dialog.seen = true;
    } else if (gui.dialog.seen) {
        GuiEvent event;
        event.type = BB3_SCRIPT_EVENT_DIALOG_RESULT;
        event.request = gui.dialog.request;
        gui.dialog = ScriptDialog();
        pushEvent(gui, std::move(event));
    }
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
