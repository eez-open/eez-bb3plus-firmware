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

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <mutex>
#include <string>
#include <vector>

#include <eez/core/util.h>
#include <eez/gui/gui.h>

#include <bb3/firmware.h>
#include <bb3/tasks.h>
#include <bb3/scpi/scpi.h>
#include <bb3/storage/storage.h>
#include <bb3/storage/file.h>
#include <bb3/storage/buffered_file.h>
#include <bb3/scripting/scripting.h>
#include <bb3/scripting/plugins.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/scripts_page.h>
#include <bb3/gui/document.h>

namespace eez {
namespace gui {
namespace scripts_page {

static const size_t MAX_DESCRIPTION_LENGTH = 80;

// the page shows nothing during the first second of the loading, then
// "Loading..."
static const uint32_t LOADING_TEXT_DELAY_MS = 1000;

struct ScriptItem {
    // without the extension
    std::string name;
    std::string fileName;
    std::string description;
    bool isApp;
};

// The list the page shows (GUI thread). Its texts are in static memory: a
// widget keeps the value of the last frame (a pointer to the text) to compare
// it with the new one, also after a new list has come.
struct ShownItem {
    uint16_t name;
    uint16_t fileName;
    uint16_t description;
    bool isApp;
};
static const size_t MAX_SHOWN_ITEMS = 256;
static const size_t TEXT_MEMORY_SIZE = 64 * 1024;
static ShownItem g_shownItems[MAX_SHOWN_ITEMS];
static size_t g_numShownItems;
// the last character is always 0
static char g_textMemory[TEXT_MEMORY_SIZE];

// false until the first list after open() is here
static bool g_ready;
static uint32_t g_loadStartTime;

// the list the background thread has read, until the GUI thread takes it
static std::mutex g_loadedMutex;
static std::vector<ScriptItem> g_loadedItems;
static bool g_hasLoadedItems;

////////////////////////////////////////////////////////////////////////////////
// The background thread

// The description of a script: the text of its first comment line that has
// text, without the "#" and the spaces around it. The "#" lines without text
// before it (e.g. the first line of a license header) are skipped. Empty if
// the file doesn't start with a comment.
static void readDescription(storage::BufferedFileRead &file, char *description, size_t size) {
    description[0] = 0;

    storage::matchZeroOrMoreSpaces(file);
    while (file.peek() == '#') {
        file.read();

        // the rest of the line
        size_t length = 0;
        int c;
        while ((c = file.peek()) != -1 && c != '\n') {
            file.read();
            if (length + 1 < size) {
                description[length++] = (char)c;
            }
        }
        description[length] = 0;

        // without the spaces around it (and the '\r' of a CRLF line end)
        auto isSpace = [](char ch) { return ch == ' ' || ch == '\t' || ch == '\r'; };
        while (length > 0 && isSpace(description[length - 1])) {
            description[--length] = 0;
        }
        size_t start = 0;
        while (start < length && isSpace(description[start])) {
            start++;
        }
        if (start < length) {
            memmove(description, description + start, length - start + 1);
            return;
        }

        // the next line
        description[0] = 0;
        storage::matchZeroOrMoreSpaces(file);
    }
}

static void catalogCallback(void *param, const storage::CatalogEntry &entry) {
    auto &items = *static_cast<std::vector<ScriptItem> *>(param);

    // hidden
    if (entry.name[0] == '.') {
        return;
    }

    // the apps and the scripts a plugin runs
    bool isApp = entry.type == FILE_TYPE_APP;
    if (!isApp && (entry.type == FILE_TYPE_DIRECTORY || !scripting::findPlugin(entry.name))) {
        return;
    }

    ScriptItem item;
    item.fileName = entry.name;
    item.isApp = isApp;

    const char *extension = strrchr(entry.name, '.');
    item.name = extension ? std::string(entry.name, extension - entry.name) : std::string(entry.name);

    // an app is a binary file, it has no description
    if (!isApp) {
        char filePath[MAX_PATH_LENGTH + 1];
        if (snprintf(filePath, sizeof(filePath), "%s/%s", SCRIPTS_DIR, entry.name) < (int)sizeof(filePath)) {
            storage::File file;
            if (file.open(filePath, storage::File::MODE_READ)) {
                storage::BufferedFileRead bufferedFile(file);
                char description[MAX_DESCRIPTION_LENGTH + 1];
                readDescription(bufferedFile, description, sizeof(description));
                item.description = description;
                file.close();
            }
        }
    }

    items.push_back(std::move(item));
}

void doLoad() {
    std::vector<ScriptItem> items;

    // no folder: no scripts
    int numFiles;
    int err;
    storage::catalog(SCRIPTS_DIR, &items, catalogCallback, &numFiles, &err);

    std::sort(items.begin(), items.end(), [](const ScriptItem &a, const ScriptItem &b) {
        int result = strcicmp(a.name.c_str(), b.name.c_str());
        return result != 0 ? result < 0 : a.fileName < b.fileName;
    });

    std::lock_guard<std::mutex> lock(g_loadedMutex);
    g_loadedItems = std::move(items);
    g_hasLoadedItems = true;
}

static void load() {
    if (isBackgroundThread()) {
        doLoad();
    } else {
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_SCRIPTS_LOAD);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The GUI thread

void open() {
    reload();
    pushPage(PAGE_ID_SCRIPTS);
}

void reload() {
    g_ready = false;
    g_loadStartTime = millis();
    load();
}

void pushBeforeScriptGui() {
    // the pushed page would replace these pages (AppContext::pushPage), they
    // go first
    int activePageId = getActivePageId();
    if (activePageId == EEZ_PAGE_ID_ASYNC_OPERATION_IN_PROGRESS || activePageId == INTERNAL_PAGE_ID_TOAST_MESSAGE) {
        popPage();
    }

    if (getActivePageId() != PAGE_ID_SCRIPTS) {
        open();
    }
}

void onStorageFileChange(const char *filePath) {
    if (!isPageOnStack(PAGE_ID_SCRIPTS)) {
        return;
    }

    char dirPath[MAX_PATH_LENGTH + 1];
    getParentDir(filePath, dirPath);
    if (strcmp(dirPath, SCRIPTS_DIR) == 0) {
        // the page shows the old list until the new one is here
        load();
    }
}

// the list the background thread has read, if there is a new one: into the
// shown items (the items for which there is no room are left out)
static void takeLoadedItems() {
    std::vector<ScriptItem> items;
    {
        std::lock_guard<std::mutex> lock(g_loadedMutex);
        if (!g_hasLoadedItems) {
            return;
        }
        items = std::move(g_loadedItems);
        g_loadedItems.clear();
        g_hasLoadedItems = false;
    }

    size_t textSize = 0;
    auto addText = [&textSize](const std::string &text, uint16_t &offset) {
        if (textSize + text.size() + 1 > TEXT_MEMORY_SIZE - 1) {
            return false;
        }
        offset = (uint16_t)textSize;
        memcpy(g_textMemory + textSize, text.c_str(), text.size() + 1);
        textSize += text.size() + 1;
        return true;
    };

    g_numShownItems = 0;
    for (auto &item : items) {
        if (g_numShownItems == MAX_SHOWN_ITEMS) {
            break;
        }
        ShownItem &shownItem = g_shownItems[g_numShownItems];
        if (!addText(item.name, shownItem.name) || !addText(item.fileName, shownItem.fileName) ||
            !addText(item.description, shownItem.description)) {
            break;
        }
        shownItem.isApp = item.isApp;
        g_numShownItems++;
    }

    g_ready = true;
}

static const ShownItem *getItem(int index) {
    return index >= 0 && index < (int)g_numShownItems ? &g_shownItems[index] : nullptr;
}

static const char *getText(uint16_t offset) {
    return g_textMemory + offset;
}

static bool getFilePath(const ShownItem &item, char *filePath, size_t size) {
    return snprintf(filePath, size, "%s/%s", SCRIPTS_DIR, getText(item.fileName)) < (int)size;
}

static bool isRunning(const ShownItem &item) {
    char scriptPath[MAX_PATH_LENGTH + 1];
    scripting::getScriptPath(scriptPath, sizeof(scriptPath));
    if (scripting::isIdle() || !scriptPath[0]) {
        return false;
    }
    char filePath[MAX_PATH_LENGTH + 1];
    return getFilePath(item, filePath, sizeof(filePath)) && strcmp(filePath, scriptPath) == 0;
}

// A touch on a script: starts it, or shows the GUI of the running script.
static void selectItem(int index) {
    auto item = getItem(index);
    if (!item) {
        return;
    }

    if (isRunning(*item)) {
        if (scripting::hasHiddenGui()) {
            scripting::showGui();
        } else {
            g_deviceAppContext.infoMessage("The script has no GUI");
        }
        return;
    }

    if (!scripting::isIdle()) {
        g_deviceAppContext.infoMessage("Another script is running!");
        return;
    }

    char filePath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(*item, filePath, sizeof(filePath))) {
        scpiErrorMessage(SCPI_ERROR_FILE_NAME_ERROR);
        return;
    }
    scripting::startScript(filePath);
}

} // namespace scripts_page

using namespace scripts_page;

// 0: loading (the first second), 1: loading, 2: the list, 3: no scripts
void data_scripts_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        takeLoadedItems();
        if (!g_ready) {
            value = millis() - g_loadStartTime < LOADING_TEXT_DELAY_MS ? 0 : 1;
        } else {
            value = g_numShownItems == 0 ? 3 : 2;
        }
    }
}

void data_scripts(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = (int)g_numShownItems;
    }
}

void data_scripts_item_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto item = getItem(widgetCursor.cursor);
        if (item) {
            value = Value(getText(item->name), VALUE_TYPE_STRING, STRING_OPTIONS_FILE_ELLIPSIS);
        }
    }
}

void data_scripts_item_description(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto item = getItem(widgetCursor.cursor);
        if (item) {
            value = getText(item->description);
        }
    }
}

void data_scripts_item_has_description(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto item = getItem(widgetCursor.cursor);
        value = item && *getText(item->description) ? 1 : 0;
    }
}

// the Icons_Ui24 icon: the grid for an app, ">_" for a script of a plugin
void data_scripts_item_icon(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto item = getItem(widgetCursor.cursor);
        if (item) {
            value = item->isApp ? "\u00b2" : "}";
        }
    }
}

// 0: no script runs (a touch starts it), 1: it runs, 2: another script runs
void data_scripts_item_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto item = getItem(widgetCursor.cursor);
        if (!item || scripting::isIdle()) {
            value = 0;
        } else {
            value = isRunning(*item) ? 1 : 2;
        }
    }
}

// Scripts in the main menu: the hidden GUI of the running script, otherwise
// the Scripts page
void action_show_scripts() {
    if (scripting::hasHiddenGui()) {
        scripting::showGui();
    } else {
        scripts_page::open();
    }
}

void action_scripts_select_item() {
    selectItem(getFoundWidgetAtDown().cursor);
}

void action_scripts_stop_script() {
    scripting::stopScript();
}

} // namespace gui
} // namespace eez
