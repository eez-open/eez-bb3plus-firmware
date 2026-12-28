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
#include <bb3/platform/platform.h>

#include <bb3/system_update/firmware_image.h>
#include <bb3/system_update/firmware_list.h>
#include <bb3/system_update/firmware_mcu.h>
#include <bb3/system_update/software_update.h>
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
static bool g_selectedFileIsHostPath;

static void startUpdate() {
    system_update::start(g_selectedTarget, g_selectedFilePath.c_str(), g_selectedFileIsHostPath);
}

static void askToUpdate(const char *filePath, bool isHostPath) {
    g_selectedFilePath = filePath;
    g_selectedFileIsHostPath = isHostPath;

    const char *fileName = system_update::getFileName(filePath);

    std::string description;
    std::string error;
    if (!system_update::checkFile(g_selectedTarget, filePath, isHostPath, description, error)) {
        static char errorMessage[256];
        snprintf(errorMessage, sizeof(errorMessage), "%s", error.c_str());
        g_deviceAppContext.errorMessage(errorMessage);
        return;
    }

    static char message[320];
    snprintf(message, sizeof(message), "Update %s with %s, %s?", system_update::getTargetName(g_selectedTarget).c_str(), fileName, description.c_str());
    g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO, message, startUpdate, nullptr, nullptr);
}

static void onFirmwareFileSelected(const char *filePath) {
    askToUpdate(filePath, false);
}

static void browseForFirmwareFile() {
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

// The choice for a target: the firmware files of BB3+ (firmware_list.h) and a
// file of the storage.
static const int MAX_FIRMWARE_CHOICES = 8;
static std::vector<system_update::FirmwareFile> g_firmwareChoices;
static std::string g_firmwareChoiceLabels[MAX_FIRMWARE_CHOICES];

// the items of the choice: the firmware files, then a file of the storage
static void firmwareChoices(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    int numFiles = (int)g_firmwareChoices.size();
    int cursor = widgetCursor.cursor;
    if (cursor < 0 || cursor > numFiles) {
        return;
    }
    if (operation == DATA_OPERATION_GET_VALUE) {
        value = (uint8_t)cursor;
    } else if (operation == DATA_OPERATION_GET_LABEL) {
        value = cursor < numFiles ? g_firmwareChoiceLabels[cursor].c_str() : "From a file";
    }
}

static void onFirmwareChoiceSelected(uint16_t value) {
    popPage();
    if (value < g_firmwareChoices.size()) {
        std::string path = g_firmwareChoices[value].path;
        askToUpdate(path.c_str(), true);
    } else {
        browseForFirmwareFile();
    }
}

// Files with the same name and version are for the same module only if they are
// for the same hardware too.
static bool isSameHardware(const system_update::FirmwareInfo &a, const system_update::FirmwareInfo &b) {
    return a.moduleRevision == b.moduleRevision && a.mcu == b.mcu;
}

// "DCP405+ 0.1", with the hardware if a choice is for another one of the same
// module: "DCP405+ 0.1, R4B5 (STM32H523/533)"
static std::string getFirmwareChoiceLabel(const system_update::FirmwareInfo &info) {
    std::string label = info.name + " " + system_update::getVersionText(info.firmwareVersion);
    for (const system_update::FirmwareFile &choice : g_firmwareChoices) {
        if (choice.info.name == info.name && !isSameHardware(choice.info, info)) {
            label += ", " + system_update::getRevisionText(info.moduleRevision);
            const system_update::Mcu *mcu = system_update::findMcu(info.mcu);
            if (mcu) {
                label += std::string(" (") + mcu->name + ")";
            }
            break;
        }
    }
    return label;
}

static void selectFirmwareFile(int target) {
    if (system_update::isRunning()) {
        return;
    }

    g_selectedTarget = target;

    g_firmwareChoices.clear();
    for (const system_update::FirmwareFile &file : system_update::getFirmwareFiles(target)) {
        // of the same version for the same hardware only the first
        bool found = false;
        for (const system_update::FirmwareFile &choice : g_firmwareChoices) {
            found = found || (choice.info.name == file.info.name && choice.info.firmwareVersion == file.info.firmwareVersion && isSameHardware(choice.info, file.info));
        }
        if (!found && g_firmwareChoices.size() < (size_t)MAX_FIRMWARE_CHOICES) {
            g_firmwareChoices.push_back(file);
        }
    }

    if (g_firmwareChoices.empty()) {
        browseForFirmwareFile();
        return;
    }

    for (size_t i = 0; i < g_firmwareChoices.size(); i++) {
        g_firmwareChoiceLabels[i] = getFirmwareChoiceLabel(g_firmwareChoices[i].info);
    }
    pushSelectFromEnumPage(firmwareChoices, 0xFFFF, nullptr, onFirmwareChoiceSelected);
}

////////////////////////////////////////////////////////////////////////////////
// BB3+ itself (software_update.h)

static void installUpdate() {
    if (!software_update::install()) {
        g_deviceAppContext.errorMessage("The update can't be started.");
    }
}

static void rollbackUpdate() {
    if (!software_update::rollback()) {
        g_deviceAppContext.errorMessage("The update can't be started.");
    }
}

void askToInstallUpdate() {
    auto status = software_update::getStatus();
    if (status.available.empty()) {
        return;
    }
    static char message[256];
    snprintf(message, sizeof(message), "Install BB3+ %s? The outputs are switched off and BB3+ is restarted.", status.available.c_str());
    g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO, message, installUpdate, nullptr, nullptr);
}

enum SoftwareChoice {
    SOFTWARE_CHOICE_INSTALL,
    SOFTWARE_CHOICE_CHECK,
    SOFTWARE_CHOICE_RESTART,
    SOFTWARE_CHOICE_ROLLBACK
};

// the items of the choice, made by action_system_update_select_software
struct SoftwareChoiceItem {
    SoftwareChoice choice;
    std::string label;
};
static std::vector<SoftwareChoiceItem> g_softwareChoices;

static void softwareChoices(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    int cursor = widgetCursor.cursor;
    if (cursor < 0 || cursor >= (int)g_softwareChoices.size()) {
        return;
    }
    if (operation == DATA_OPERATION_GET_VALUE) {
        value = (uint8_t)g_softwareChoices[cursor].choice;
    } else if (operation == DATA_OPERATION_GET_LABEL) {
        value = g_softwareChoices[cursor].label.c_str();
    }
}

static void onSoftwareChoiceSelected(uint16_t value) {
    popPage();
    auto status = software_update::getStatus();
    if (value == SOFTWARE_CHOICE_INSTALL) {
        if (status.isDownloaded) {
            askToInstallUpdate();
        } else {
            // the question comes after the download
            software_update::download(true);
        }
    } else if (value == SOFTWARE_CHOICE_CHECK) {
        software_update::check();
    } else if (value == SOFTWARE_CHOICE_RESTART) {
        action_system_update_restart();
    } else if (value == SOFTWARE_CHOICE_ROLLBACK) {
        static char message[256];
        snprintf(message, sizeof(message), "Go back to BB3+ %s? The outputs are switched off and BB3+ is restarted.", status.previous.c_str());
        g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO, message, rollbackUpdate, nullptr, nullptr);
    }
}

void action_system_update_select_software() {
    auto status = software_update::getStatus();
    if (status.state == software_update::STATE_NOT_SUPPORTED) {
        g_deviceAppContext.infoMessage("BB3+ is not installed from a package.");
        return;
    }
    if (status.state != software_update::STATE_IDLE && status.state != software_update::STATE_FAILED) {
        return;
    }

    g_softwareChoices.clear();
    if (!status.available.empty()) {
        g_softwareChoices.push_back({ SOFTWARE_CHOICE_INSTALL, "Install " + status.available });
    }
    g_softwareChoices.push_back({ SOFTWARE_CHOICE_CHECK, "Check for updates" });
    if (status.needsRestart) {
        g_softwareChoices.push_back({ SOFTWARE_CHOICE_RESTART, "Restart BB3+" });
    }
    if (!status.previous.empty()) {
        g_softwareChoices.push_back({ SOFTWARE_CHOICE_ROLLBACK, "Go back to " + status.previous });
    }
    pushSelectFromEnumPage(softwareChoices, 0xFFFF, nullptr, onSoftwareChoiceSelected);
}

// e.g. "1.2.0, 1.3.0 available"
static std::string getSoftwareInfo() {
    auto status = software_update::getStatus();
    char progress[16] = "";
    if (status.progress >= 0) {
        snprintf(progress, sizeof(progress), " %d %%", status.progress);
    }
    switch (status.state) {
    case software_update::STATE_CHECKING:
        return "Checking ...";
    case software_update::STATE_DOWNLOADING:
        return "Downloading " + status.available + progress;
    case software_update::STATE_INSTALLING:
        return "Installing ...";
    case software_update::STATE_FAILED:
        return status.message;
    default:
        break;
    }
    if (status.needsRestart) {
        return status.running + ", restart for the new version";
    }
    if (!status.available.empty()) {
        return status.running + ", " + status.available + " available";
    }
    if (!status.hasSource) {
        return status.running + ", updated by hand";
    }
    return status.running + (status.checkTime ? ", up to date" : "");
}

void data_system_update_software_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value::makeStringRef(getSoftwareInfo().c_str(), -1, 0x6c1f2a05);
    }
}

void data_system_update_software_suggested(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto status = software_update::getStatus();
        value = status.needsRestart || !status.available.empty() || status.state == software_update::STATE_FAILED ? 1 : 0;
    }
}

void data_system_update_check_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::devConf.updateCheckEnabled;
    } else if (operation == DATA_OPERATION_SET) {
        persist_conf::setUpdateCheckEnabled(value.getInt() != 0);
    }
}

////////////////////////////////////////////////////////////////////////////////

static void showSystemUpdatePage() {
    openPage(PAGE_ID_SYSTEM_UPDATE);
}

void showSystemUpdateMessages() {
    if (platform::isSafeMode()) {
        pushPage(PAGE_ID_SYSTEM_UPDATE);
        g_deviceAppContext.errorMessage("Safe mode: the modules are not started.\nBB3+ ended with an error several times.");
    } else if (modules::isFirmwareUpdateNeeded()) {
        g_deviceAppContext.errorMessage("A module needs a firmware update", showSystemUpdatePage, "System update");
    }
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

static void getTargetInfoValue(int target, Value &value) {
    value = Value::makeStringRef(system_update::getTargetInfoText(system_update::getTargetInfo(target)).c_str(), -1, 0x6c1f2a04);
}

// the target needs an update or a newer firmware is available
static bool isUpdateSuggested(int target) {
    auto state = system_update::getTargetInfo(target).state;
    return state == system_update::TARGET_STATE_UPDATE_NEEDED || state == system_update::TARGET_STATE_UPDATE_AVAILABLE;
}

// the firmware of the targets, e.g. "DCP405+ 0.1, 0.2 available"
void data_system_update_sysmcu_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        getTargetInfoValue(system_update::TARGET_SYSMCU, value);
    }
}

void data_system_update_slot_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        getTargetInfoValue(widgetCursor.cursor, value);
    }
}

// 1: the row is highlighted
void data_system_update_sysmcu_suggested(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isUpdateSuggested(system_update::TARGET_SYSMCU) ? 1 : 0;
    }
}

void data_system_update_slot_suggested(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isUpdateSuggested(widgetCursor.cursor) ? 1 : 0;
    }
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

// system_update::FinishAction: 0 none, 1 shutdown, 2 restart. In the safe mode
// BB3+ can always be restarted, to leave it.
void data_system_update_finish_action(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto status = system_update::getStatus();
        auto finishAction = status.state == system_update::STATE_SUCCEEDED ? status.finishAction : system_update::FINISH_ACTION_NONE;
        if (platform::isSafeMode() && finishAction == system_update::FINISH_ACTION_NONE && status.state != system_update::STATE_RUNNING) {
            finishAction = system_update::FINISH_ACTION_RESTART;
        }
        value = (int)finishAction;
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
