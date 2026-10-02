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



#include <string.h>

#include <bb3/firmware.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/keypad.h>
#include <bb3/gui/page_user_profiles.h>
#include <bb3/gui/file_manager.h>

#include <scpi/scpi.h>

#include <bb3/gui/document.h>

using namespace eez::gui;

namespace eez {
namespace gui {

static int g_selectedProfileLocation = -1;
// the profile name to save (save, edit name)
static char g_name[PROFILE_NAME_MAX_LENGTH + 1];

static UserProfilesPage *getUserProfileSettingsPage() {
    Page *page = getPage(PAGE_ID_USER_PROFILE_SETTINGS);
    if (!page) {
        page = getPage(PAGE_ID_USER_PROFILE_0_SETTINGS);
    }
    return (UserProfilesPage *)page;
}


int UserProfilesPage::getSelectedProfileLocation() {
    if (getActivePageId() == PAGE_ID_USER_PROFILE_0_SETTINGS || getActivePageId() == PAGE_ID_USER_PROFILE_SETTINGS) {
        return g_selectedProfileLocation;
    }
    return -1;
}

void UserProfilesPage::showProfile() {
    g_selectedProfileLocation = getFoundWidgetAtDown().cursor;
    pushPage(g_selectedProfileLocation == 0 ? PAGE_ID_USER_PROFILE_0_SETTINGS : PAGE_ID_USER_PROFILE_SETTINGS);
}

////////////////////////////////////////////////////////////////////////////////

void UserProfilesPage::toggleAutoRecall() {
    bool enable = persist_conf::isProfileAutoRecallEnabled() ? false : true;
    persist_conf::enableProfileAutoRecall(enable);
}

void UserProfilesPage::toggleIsAutoRecallLocation() {
    if (g_selectedProfileLocation == 0 || profile::isValid(g_selectedProfileLocation)) {
        persist_conf::setProfileAutoRecallLocation(g_selectedProfileLocation);
    }
}

////////////////////////////////////////////////////////////////////////////////

void UserProfilesPage::saveProfile() {
    if (g_selectedProfileLocation > 0) {
        if (profile::isValid(g_selectedProfileLocation)) {
            areYouSure(onSaveYes);
        } else {
            onSaveYes();
        }
    }
}

void UserProfilesPage::onSaveYes() {
    if (g_selectedProfileLocation > 0) {
        char name[PROFILE_NAME_MAX_LENGTH + 1];
        profile::getSaveName(g_selectedProfileLocation, name, sizeof(name));

        startTextKeypad(0, name, 0, PROFILE_NAME_MAX_LENGTH, false, onSaveEditNameOk, 0);
    } else {
        onSaveFinish();
    }
}

void UserProfilesPage::onSaveEditNameOk(char *name) {
    onSaveFinish(name, popPage);
}

void UserProfilesPage::onSaveFinish(char *name, void (*callback)()) {
    if (callback) {
        callback();
    }

    stringCopy(g_name, sizeof(g_name), name);

    showProgressPageWithoutAbort("Saving profile...");

    sendMessageToBackgroundThread(BACKGROUND_MESSAGE_USER_PROFILES_PAGE_SAVE);
}

void UserProfilesPage::doSaveProfile() {
    int err = SCPI_ERROR_NO_ERROR;
    profile::saveToLocation(g_selectedProfileLocation, g_name, true, &err);

    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_USER_PROFILES_PAGE_ASYNC_OPERATION_FINISHED, err);
}

////////////////////////////////////////////////////////////////////////////////

void UserProfilesPage::recallProfile() {
    if (g_selectedProfileLocation > 0 && profile::isValid(g_selectedProfileLocation)) {
        showProgressPageWithoutAbort("Recalling profile...");

        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_USER_PROFILES_PAGE_RECALL);
    }
}

void UserProfilesPage::doRecallProfile() {
    int err = SCPI_ERROR_NO_ERROR;
    profile::recallFromLocation(g_selectedProfileLocation, 0, true, &err);

    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_USER_PROFILES_PAGE_ASYNC_OPERATION_FINISHED, err);
}

////////////////////////////////////////////////////////////////////////////////

void UserProfilesPage::importProfile() {
    if (g_selectedProfileLocation > 0) {
        file_manager::browseForFile("Import profile", "/Profiles", FILE_TYPE_PROFILE, file_manager::DIALOG_TYPE_OPEN, onImportProfileFileSelected);
    }
}

void UserProfilesPage::onImportProfileFileSelected(const char *profileFilePath) {
    auto *page = (UserProfilesPage *)getUserProfileSettingsPage();
    stringCopy(page->m_profileFilePath, sizeof(page->m_profileFilePath), profileFilePath);
    
    showProgressPageWithoutAbort("Importing profile...");

    sendMessageToBackgroundThread(BACKGROUND_MESSAGE_USER_PROFILES_PAGE_IMPORT);
}

void UserProfilesPage::doImportProfile() {
    auto *page = (UserProfilesPage *)getUserProfileSettingsPage();

    int err = SCPI_ERROR_NO_ERROR;
    profile::importFileToLocation(page->m_profileFilePath, g_selectedProfileLocation, true, &err);

    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_USER_PROFILES_PAGE_ASYNC_OPERATION_FINISHED, err);
}

////////////////////////////////////////////////////////////////////////////////

void UserProfilesPage::exportProfile() {
    if (profile::isValid(g_selectedProfileLocation)) {
        file_manager::browseForFile("Export profile as", "/Profiles", FILE_TYPE_PROFILE, file_manager::DIALOG_TYPE_SAVE, onExportProfileFileSelected);
    }
}

void UserProfilesPage::onExportProfileFileSelected(const char *profileFilePath) {
    auto *page = (UserProfilesPage *)getUserProfileSettingsPage();
    stringCopy(page->m_profileFilePath, sizeof(page->m_profileFilePath), profileFilePath);
    
    showProgressPageWithoutAbort("Exporting profile...");

    sendMessageToBackgroundThread(BACKGROUND_MESSAGE_USER_PROFILES_PAGE_EXPORT);
}

void UserProfilesPage::doExportProfile() {
    auto *page = (UserProfilesPage *)getUserProfileSettingsPage();

    int err = SCPI_ERROR_NO_ERROR;
    profile::exportLocationToFile(g_selectedProfileLocation, page->m_profileFilePath, true, &err);

    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_USER_PROFILES_PAGE_ASYNC_OPERATION_FINISHED, err);
}

////////////////////////////////////////////////////////////////////////////////

void UserProfilesPage::deleteProfile() {
    if (g_selectedProfileLocation > 0 && profile::isValid(g_selectedProfileLocation)) {
        areYouSure(onDeleteProfileYes);
    }
}

void UserProfilesPage::onDeleteProfileYes() {
    showProgressPageWithoutAbort("Deleting profile...");

    sendMessageToBackgroundThread(BACKGROUND_MESSAGE_USER_PROFILES_PAGE_DELETE);
}

void UserProfilesPage::doDeleteProfile() {
    int err = SCPI_ERROR_NO_ERROR;
    profile::deleteLocation(g_selectedProfileLocation, true, &err);

    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_USER_PROFILES_PAGE_ASYNC_OPERATION_FINISHED, err);
}

////////////////////////////////////////////////////////////////////////////////

void UserProfilesPage::editName() {
    if (g_selectedProfileLocation > 0 && profile::isValid(g_selectedProfileLocation)) {
        char name[PROFILE_NAME_MAX_LENGTH + 1];
        profile::getName(g_selectedProfileLocation, name, sizeof(name));
        startTextKeypad(0, name, 0, PROFILE_NAME_MAX_LENGTH, false, onEditNameOk, 0);
    }
}

void UserProfilesPage::onEditNameOk(char *newName) {
    stringCopy(g_name, sizeof(g_name), newName);

    popPage();

    showProgressPageWithoutAbort("Saving profile name...");

    sendMessageToBackgroundThread(BACKGROUND_MESSAGE_USER_PROFILES_PAGE_EDIT_NAME);
}

void UserProfilesPage::doEditName() {
    int err = SCPI_ERROR_NO_ERROR;
    profile::setName(g_selectedProfileLocation, g_name, true, &err);

    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_USER_PROFILES_PAGE_ASYNC_OPERATION_FINISHED, err);
}

////////////////////////////////////////////////////////////////////////////////

void UserProfilesPage::onAsyncOperationFinished(int16_t err) {
    hideProgressPage();
    if (err != SCPI_ERROR_NO_ERROR) {
		scpiErrorMessage(err);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The data and action handlers of the user profiles pages (PAGE_ID_USER_PROFILES,
// PAGE_ID_USER_PROFILE_SETTINGS, PAGE_ID_USER_PROFILE_0_SETTINGS)

void data_profiles_list(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = NUM_PROFILE_LOCATIONS - 1; // do not show last location in GUI
    }
}

void data_profiles_auto_recall_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(persist_conf::isProfileAutoRecallEnabled());
    }
}

void data_profiles_auto_recall_location(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(persist_conf::getProfileAutoRecallLocation());
    }
}

// the children of the Select widget profile_status (user profile settings page)
enum ProfileStatus {
    PROFILE_STATUS_EMPTY,
    PROFILE_STATUS_VALID,
    PROFILE_STATUS_LOADING
};

void data_profile_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        int selectedProfileLocation = UserProfilesPage::getSelectedProfileLocation();
        if (selectedProfileLocation != -1) {
            if (profile::isLoaded(selectedProfileLocation)) {
                value = profile::isValid(selectedProfileLocation) ? PROFILE_STATUS_VALID : PROFILE_STATUS_EMPTY;
            } else {
                value = PROFILE_STATUS_LOADING;
            }
        }
    }
}

// the profile location (number), the list shows "[ <location> ]"
void data_profile_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int selectedProfileLocation = UserProfilesPage::getSelectedProfileLocation();
        if (selectedProfileLocation != -1) {
            value = selectedProfileLocation;
        } else if (cursor >= 0) {
            value = cursor;
        }
    }
}

// the profile name
void data_profile_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int selectedProfileLocation = UserProfilesPage::getSelectedProfileLocation();
        if (selectedProfileLocation != -1) {
            profile::Parameters *profile = profile::getProfileParameters(selectedProfileLocation);
            if (profile) {
                value = Value(profile->name);
            }
        } else if (cursor >= 0) {
            static char name[PROFILE_NAME_MAX_LENGTH + 1];
            profile::getName(cursor, name, sizeof(name));
            value = name;
        }
    }
}

void data_profile_is_auto_recall_location(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        int selectedProfileLocation = UserProfilesPage::getSelectedProfileLocation();
        if (selectedProfileLocation != -1) {
            value = persist_conf::getProfileAutoRecallLocation() == selectedProfileLocation;
        }
    }
}

void action_show_user_profiles() {
    showPage(PAGE_ID_USER_PROFILES);
}

void action_show_user_profile_settings() {
    ((UserProfilesPage *)getActivePage())->showProfile();
}

void action_profiles_toggle_auto_recall() {
    UserProfilesPage::toggleAutoRecall();
}

void action_profile_toggle_is_auto_recall_location() {
    ((UserProfilesPage *)getActivePage())->toggleIsAutoRecallLocation();
}

void action_profile_recall() {
    ((UserProfilesPage *)getActivePage())->recallProfile();
}

void action_profile_save() {
    ((UserProfilesPage *)getActivePage())->saveProfile();
}

void action_profile_import() {
    ((UserProfilesPage *)getActivePage())->importProfile();
}

void action_profile_export() {
    ((UserProfilesPage *)getActivePage())->exportProfile();
}

void action_profile_delete() {
    ((UserProfilesPage *)getActivePage())->deleteProfile();
}

void action_profile_edit_name() {
    ((UserProfilesPage *)getActivePage())->editName();
}

} // namespace gui
} // namespace eez
