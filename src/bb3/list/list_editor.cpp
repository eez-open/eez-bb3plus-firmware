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

// The list editor (page edit_list), opened from the page of a module
// with the edit_lists action. It edits the lists of the power channel of the
// selected slot: the page edits a copy and sets the whole list, the list files
// are imported and exported here, and the exit condition of the list is the
// TRIGger:EXIT:CONDition of the module.

#include <eez/conf-internal.h>

#include <eez/gui/gui.h>
#include <eez/flow/flow.h>
#include <eez/flow/flow_defs_v3.h>

#include <bb3/firmware.h>
#include <bb3/storage/file_type.h>
#include <bb3/hmi.h>
#include <bb3/power_channels.h>
#include <bb3/list/list_program.h>
#include <bb3/list/list_editor.h>

#include <bb3/module/module-scpi-client.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/data.h>
#include <bb3/gui/file_manager.h>

#include <bb3/gui/document.h>

using namespace eez::gui;

namespace eez {
namespace gui {

static const int NUM_TRIGGER_ON_LIST_STOP = sizeof(TRIGGER_ON_LIST_STOP_MNEMONICS) / sizeof(TRIGGER_ON_LIST_STOP_MNEMONICS[0]);

// incremented when the page has to reload the lists (opened, imported from a file)
static uint32_t g_listsVersion;

// TRIGger:EXIT:CONDition of the channel, read when the editor is shown
static bb3_list_stop_t g_triggerOnListStop;

// the first power channel of the selected slot, -1 if none
static int getSelectedSlotPowerChannelIndex() {
    return power_channels::getFirstPowerChannelIndex(hmi::g_selectedSlotIndex);
}

static void readTriggerOnListStop() {
    g_triggerOnListStop = BB3_LIST_STOP_OUTPUT_OFF;

    int powerChannelIndex = getSelectedSlotPowerChannelIndex();
    if (powerChannelIndex == -1) {
        return;
    }

    modules::ScpiResult result;
    int triggerOnListStop;
    if (
        !modules::ScpiClient(power_channels::getChannelAddress(powerChannelIndex)).query("TRIG:EXIT:COND?", result) &&
        result.getChoice(0, TRIGGER_ON_LIST_STOP_MNEMONICS, NUM_TRIGGER_ON_LIST_STOP, triggerOnListStop)
    ) {
        g_triggerOnListStop = (bb3_list_stop_t)triggerOnListStop;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The lists, as flow arrays

static void listDataOperation(
    float *(*getList)(int, uint16_t *),
    void (*setList)(int, float *, uint16_t),
    DataOperationEnum operation, Value &value
) {
    int powerChannelIndex = getSelectedSlotPowerChannelIndex();
    if (powerChannelIndex == -1) {
        return;
    }

    if (operation == DATA_OPERATION_GET) {
        uint16_t listLength;
        float *list = getList(powerChannelIndex, &listLength);
        value = Value::makeArrayRef(listLength, flow::defs_v3::ARRAY_TYPE_FLOAT, 0x3b9f6c21);
        auto array = value.getArray();
        if (!array) {
            // out of memory, the value is null
            return;
        }
        for (uint16_t i = 0; i < listLength; i++) {
            array->values[i] = Value(list[i], VALUE_TYPE_FLOAT);
        }
    } else if (operation == DATA_OPERATION_SET) {
        if (!value.isArray()) {
            return;
        }
        auto array = value.getArray();
        static float list[MAX_LIST_LENGTH];
        uint16_t listLength = 0;
        for (; listLength < array->arraySize && listLength < MAX_LIST_LENGTH; listLength++) {
            list[listLength] = array->values[listLength].toFloat();
        }
        setList(powerChannelIndex, list, listLength);
    }
}

void data_channel_lists_dwell(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    listDataOperation(list::getDwellList, list::setDwellList, operation, value);
}

void data_channel_lists_voltage(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    listDataOperation(list::getVoltageList, list::setVoltageList, operation, value);
}

void data_channel_lists_current(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    listDataOperation(list::getCurrentList, list::setCurrentList, operation, value);
}

void data_channel_lists_count(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    int powerChannelIndex = getSelectedSlotPowerChannelIndex();
    if (powerChannelIndex == -1) {
        return;
    }

    if (operation == DATA_OPERATION_GET) {
        value = (int)list::getListCount(powerChannelIndex);
    } else if (operation == DATA_OPERATION_SET) {
        int count = value.toInt32();
        list::setListCount(powerChannelIndex, (uint16_t)(count < 0 ? 0 : count > MAX_LIST_COUNT ? MAX_LIST_COUNT : count));
    }
}

void data_channel_lists_version(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)g_listsVersion;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The exit condition, set in the module right away (not with the lists)

void data_ch_trigger_on_list_stop(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)g_triggerOnListStop;
    } else if (operation == DATA_OPERATION_SET) {
        int powerChannelIndex = getSelectedSlotPowerChannelIndex();
        int triggerOnListStop = value.toInt32();
        if (powerChannelIndex == -1 || triggerOnListStop < 0 || triggerOnListStop >= NUM_TRIGGER_ON_LIST_STOP) {
            return;
        }

        // as over SCPI: the follower of a pair refuses it, the tracked
        // channels get it too
        int err = modules::ScpiClient(power_channels::getChannelAddress(powerChannelIndex)).userCommand("TRIG:EXIT:COND", { TRIGGER_ON_LIST_STOP_MNEMONICS[triggerOnListStop] });
        if (err) {
            scpiErrorMessage(err);
            return;
        }

        g_triggerOnListStop = (bb3_list_stop_t)triggerOnListStop;
    }
}

////////////////////////////////////////////////////////////////////////////////

void ListEditorPage::pageAlloc() {
    readLists();
}

void ListEditorPage::pageWillAppear() {
    readTriggerOnListStop();

    bool isEdited = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_LIST_DIRTY).toBool();
    if (list::getVersion() != m_listsVersion && !isEdited) {
        readLists();
    }
}

// the flow of the page copies the lists into its variables
void ListEditorPage::readLists() {
    m_listsVersion = list::getVersion();
    g_listsVersion++;
}

void action_edit_lists() {
    pushPage(PAGE_ID_EDIT_LIST);
}

void action_show_channel_lists_insert_menu() {
    pushPage(PAGE_ID_EDIT_LIST_INSERT_MENU);
}

void action_show_channel_lists_delete_menu() {
    pushPage(PAGE_ID_EDIT_LIST_DELETE_MENU);
}

void action_show_channel_lists_file_menu() {
    pushPage(PAGE_ID_EDIT_LIST_FILE_MENU);
}

////////////////////////////////////////////////////////////////////////////////
// List files

static void onListFileImport(const char *filePath) {
    int powerChannelIndex = getSelectedSlotPowerChannelIndex();
    int err;
    if (powerChannelIndex != -1 && list::loadList(powerChannelIndex, filePath, &err)) {
        g_listsVersion++;
    } else {
        g_deviceAppContext.errorMessage("List import failed!");
    }
}

static void onListFileExport(const char *filePath) {
    int powerChannelIndex = getSelectedSlotPowerChannelIndex();
    int err;
    if (powerChannelIndex == -1 || !list::saveList(powerChannelIndex, filePath, &err)) {
        g_deviceAppContext.errorMessage("List export failed!");
    }
}

void action_channel_lists_file_import() {
    popPage();
    file_manager::browseForFile("Import list", LISTS_DIR, FILE_TYPE_LIST, file_manager::DIALOG_TYPE_OPEN, onListFileImport);
}

void action_channel_lists_file_export() {
    popPage();
    file_manager::browseForFile("Export list as", LISTS_DIR, FILE_TYPE_LIST, file_manager::DIALOG_TYPE_SAVE, onListFileExport);
}

} // namespace gui
} // namespace eez
