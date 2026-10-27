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

#include <string>

#include <bb3/conf_advanced.h>
#include <bb3/firmware.h>
#include <bb3/persist_conf.h>
#include <bb3/module/module.h>
#include <bb3/storage/file_type.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/file_manager.h>
#include <bb3/gui/document.h>

#include <bb3/system_update/firmware_image.h>
#include <bb3/system_update/system_update.h>

// The page system_update (Settings, System information): the list of the
// targets (SYSMCU and the slots), a target opens the file browser in the
// Updates folder, then the update runs and the page shows its progress and
// result.

using namespace eez::gui;

namespace eez {
namespace gui {

static int g_selectedTarget;
static std::string g_selectedFilePath;

static void startUpdate() {
    system_update::start(g_selectedTarget, g_selectedFilePath.c_str());
}

static void onFirmwareFileSelected(const char *filePath) {
    g_selectedFilePath = filePath;

    const char *fileName = strrchr(filePath, '/');
    fileName = fileName ? fileName + 1 : filePath;

    std::string description;
    std::string error;
    if (!system_update::checkFile(g_selectedTarget, filePath, description, error)) {
        static char errorMessage[256];
        snprintf(errorMessage, sizeof(errorMessage), "%s", error.c_str());
        g_deviceAppContext.errorMessage(errorMessage);
        return;
    }

    static char message[320];
    snprintf(message, sizeof(message), "Update %s with %s, %s?", system_update::getTargetName(g_selectedTarget).c_str(), fileName, description.c_str());
    g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO, message, startUpdate, nullptr, nullptr);
}

static void selectFirmwareFile(int target) {
    if (system_update::isRunning()) {
        return;
    }

    g_selectedTarget = target;

    file_manager::browseForFile(
        "Select firmware file",
        UPDATES_DIR,
        FILE_TYPE_HEX,
        file_manager::DIALOG_TYPE_OPEN,
        onFirmwareFileSelected,
        system_update::isFirmwareFile,
        [] (FileType type) {
            // .hex or .bin
            return type == FILE_TYPE_HEX || type == FILE_TYPE_OTHER;
        }
    );
}

void action_system_update_select_sysmcu() {
    selectFirmwareFile(system_update::TARGET_SYSMCU);
}

void action_system_update_select_slot() {
    int slotIndex = getFoundWidgetAtDown().cursor;
    if (slotIndex < 0 || slotIndex >= NUM_SLOTS) {
        return;
    }
    if (g_slots[slotIndex]->moduleType == MODULE_TYPE_NONE && !persist_conf::devConf.developerMode) {
        g_deviceAppContext.infoMessage("There is no module in this slot.");
        return;
    }
    selectFirmwareFile(slotIndex);
}

// While the update runs there is no back. After it finished, back to the list
// of the targets.
void action_system_update_back() {
    if (system_update::isRunning()) {
        return;
    }
    if (system_update::getStatus().state != system_update::STATE_IDLE) {
        system_update::clear();
        return;
    }
    popPage();
}

void action_system_update_shutdown() {
    g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO, "Do you want to shutdown?", eez::powerOff, nullptr, nullptr);
}

void action_system_update_restart() {
    g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO, "Do you want to restart?", eez::restart, nullptr, nullptr);
}

// 0: the list of the targets, 1: the update
void data_system_update_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = system_update::getStatus().state == system_update::STATE_IDLE ? 0 : 1;
    }
}

void data_system_update_is_running(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = system_update::isRunning();
    }
}

// 0: running, 1: succeeded, 2: failed
void data_system_update_result(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto state = system_update::getStatus().state;
        value = state == system_update::STATE_SUCCEEDED ? 1 : state == system_update::STATE_FAILED ? 2 : 0;
    }
}

// system_update::FinishAction: 0 none, 1 shutdown, 2 restart
void data_system_update_finish_action(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto status = system_update::getStatus();
        value = status.state == system_update::STATE_SUCCEEDED ? (int)status.finishAction : 0;
    }
}

void data_system_update_target(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto status = system_update::getStatus();
        value = Value::makeStringRef(status.targetName.c_str(), -1, 0x6c1f2a01);
    }
}

void data_system_update_file(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto status = system_update::getStatus();
        value = Value::makeStringRef(status.fileName.c_str(), -1, 0x6c1f2a02);
    }
}

// the current step or the result
void data_system_update_step(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto status = system_update::getStatus();
        value = Value::makeStringRef(status.step.c_str(), -1, 0x6c1f2a03);
    }
}

// 0 - 100, -1 if the step has no progress
void data_system_update_progress(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = system_update::getStatus().progress;
    }
}

} // namespace gui
} // namespace eez
