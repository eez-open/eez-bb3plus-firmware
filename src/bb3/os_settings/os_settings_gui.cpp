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
#include <string>
#include <vector>

#include <eez/core/util.h>

#include <bb3/datetime.h>
#include <bb3/firmware.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/document.h>
#include <bb3/gui/keypad.h>
#include <bb3/gui/password.h>

#include <bb3/os_settings/os_settings_gui.h>

// The settings of Linux (os_settings.h) on the pages Ethernet settings (remote access;
// the network is in page_sys_settings.cpp) and Set date and time, and the choice of the
// time zone. Nothing is changed without a touch on one of these pages: the data of a
// switch can also be set by a script.

using namespace eez::gui;

namespace eez {
namespace gui {

static void (*g_onSucceeded)();

static void onFinished(const std::string &error, const os_settings::Request &values) {
    hideProgressPage();
    if (!error.empty()) {
        static char message[256];
        snprintf(message, sizeof(message), "%s", error.c_str());
        g_deviceAppContext.errorMessage(message);
        return;
    }
    if (g_onSucceeded) {
        g_onSucceeded();
    }
}

void setOsSettings(const os_settings::Request &request, void (*onSucceeded)()) {
    g_onSucceeded = onSucceeded;
    if (os_settings::start(request, onFinished)) {
        showProgressPageWithoutAbort("Please wait ...");
    }
}

void data_os_settings_supported(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        os_settings::Status status;
        value = os_settings::getStatus(status);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The remote access: the user, the password, SSH

void data_os_user(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        os_settings::Status status;
        os_settings::getStatus(status);
        value = Value::makeStringRef(status.user.c_str(), -1, 0x2d51c7a0);
    }
}

void data_os_password(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        os_settings::Status status;
        os_settings::getStatus(status);
        value = status.isPasswordSet ? "Set" : "Not set";
    }
}

static const int OS_PASSWORD_MIN_LENGTH = 8;
static const int OS_PASSWORD_MAX_LENGTH = 64;

static std::string g_currentPassword;
static std::string g_newPassword;

static void forgetPasswords() {
    std::fill(g_currentPassword.begin(), g_currentPassword.end(), 0);
    g_currentPassword.clear();
    std::fill(g_newPassword.begin(), g_newPassword.end(), 0);
    g_newPassword.clear();
}

static void onPasswordCancel() {
    forgetPasswords();
    popPage();
}

static void onPasswordSet() {
    g_deviceAppContext.infoMessage("The password is set.");
}

static void onRetypedPassword(char *text) {
    popPage();
    if (g_newPassword != text) {
        forgetPasswords();
        g_deviceAppContext.errorMessage("Password doesn't match!");
        return;
    }
    setOsSettings({ { "action", "set_password" }, { "current", g_currentPassword }, { "password", g_newPassword } }, onPasswordSet);
    forgetPasswords();
}

static void onNewPassword(char *text) {
    if (strlen(text) < (size_t)OS_PASSWORD_MIN_LENGTH) {
        g_deviceAppContext.errorMessage("Password too short (at least 8 characters)!");
        return;
    }
    g_newPassword = text;
    startTextKeypadWithReplacePage("Retype new password: ", 0, 0, OS_PASSWORD_MAX_LENGTH, true, onRetypedPassword, onPasswordCancel);
}

static void onCurrentPassword(char *text) {
    g_currentPassword = text;
    startTextKeypadWithReplacePage("New password: ", 0, 0, OS_PASSWORD_MAX_LENGTH, true, onNewPassword, onPasswordCancel);
}

void action_os_edit_password() {
    os_settings::Status status;
    if (!os_settings::getStatus(status)) {
        return;
    }
    forgetPasswords();
    if (status.isPasswordSet) {
        startTextKeypad("Current password: ", 0, 0, OS_PASSWORD_MAX_LENGTH, true, onCurrentPassword, onPasswordCancel);
    } else {
        startTextKeypad("New password: ", 0, 0, OS_PASSWORD_MAX_LENGTH, true, onNewPassword, onPasswordCancel);
    }
}

static bool g_sshOn;

static void setSsh() {
    setOsSettings({ { "action", "set_ssh" }, { "enabled", g_sshOn ? "1" : "0" } }, nullptr);
}

void data_os_ssh_on(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    os_settings::Status status;
    if (operation == DATA_OPERATION_GET) {
        os_settings::getStatus(status);
        value = status.isSshOn ? 1 : 0;
    } else if (operation == DATA_OPERATION_SET) {
        if (getActivePageId() != PAGE_ID_SYS_SETTINGS_ETHERNET || !os_settings::getStatus(status)) {
            return;
        }
        if (!status.isSshInstalled) {
            g_deviceAppContext.errorMessage("SSH is not installed.");
            return;
        }
        g_sshOn = value.getInt() != 0;
        if (g_sshOn == status.isSshOn) {
            return;
        }
        // asked also for off: the person at the display can be another one than
        // who uses SSH
        g_deviceAppContext.yesNoDialog(
            PAGE_ID_YES_NO,
            !g_sshOn ? "Switch SSH off?" :
            !status.isPasswordSet ? "Switch SSH on? There is no password, so only a login with a key is possible." :
            !status.isSshPasswordAllowed ? "Switch SSH on? The login with the password is off in the settings of SSH, only with a key." :
            "Switch SSH on? Everyone in the network who knows the password can log in.",
            setSsh, nullptr, nullptr
        );
    }
}

////////////////////////////////////////////////////////////////////////////////
// Date and time

void data_date_time_ntp_on(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    os_settings::Status status;
    if (operation == DATA_OPERATION_GET) {
        os_settings::getStatus(status);
        value = status.isNtpOn ? 1 : 0;
    } else if (operation == DATA_OPERATION_SET) {
        if (getActivePageId() == PAGE_ID_SYS_SETTINGS_DATE_TIME && os_settings::getStatus(status)) {
            setOsSettings({ { "action", "set_ntp" }, { "enabled", value.getInt() ? "1" : "0" } }, nullptr);
        }
    }
}

// the date and the time can be set: not from the network
void data_date_time_can_set(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        os_settings::Status status;
        value = os_settings::getStatus(status) && !status.isNtpOn;
    }
}

// the date and time that is being entered
static int g_year, g_month, g_day, g_hour, g_minute;

static void setTime(int year, int month, int day, int hour, int minute, int second) {
    char text[64];
    snprintf(text, sizeof(text), "%04d-%02d-%02d %02d:%02d:%02d", year, month, day, hour, minute, second);
    setOsSettings({ { "action", "set_time" }, { "time", text } }, nullptr);
}

static void editNumber(const char *label, int value, int min, int max, void (*ok)(float)) {
    NumericKeypadOptions options;
    options.min = (float)min;
    options.max = (float)max;
    startNumericKeypad(label, Value(value), options, ok, nullptr, popPage);
}

static void onDay(float value) {
    g_day = (int)value;
    popPage();
    // the current time, not the one when the date was begun
    int year, month, day, hour, minute, second;
    datetime::breakTime(datetime::now(), year, month, day, hour, minute, second);
    setTime(g_year, g_month, g_day, hour, minute, second);
}

static void onMonth(float value) {
    static const int DAYS[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    g_month = (int)value;
    int days = DAYS[g_month - 1];
    // until 2099
    if (g_month == 2 && g_year % 4 == 0) {
        days = 29;
    }
    popPage();
    editNumber("Day", std::min(g_day, days), 1, days, onDay);
}

static void onYear(float value) {
    g_year = (int)value;
    popPage();
    editNumber("Month", g_month, 1, 12, onMonth);
}

static void onMinute(float value) {
    g_minute = (int)value;
    popPage();
    int year, month, day, hour, minute, second;
    datetime::breakTime(datetime::now(), year, month, day, hour, minute, second);
    setTime(year, month, day, g_hour, g_minute, 0);
}

static void onHour(float value) {
    g_hour = (int)value;
    popPage();
    editNumber("Minute", g_minute, 0, 59, onMinute);
}

static void beginTime() {
    int second;
    datetime::breakTime(datetime::now(), g_year, g_month, g_day, g_hour, g_minute, second);
}

void action_date_time_edit_date() {
    beginTime();
    editNumber("Year", g_year, 2026, 2099, onYear);
}

void action_date_time_edit_time() {
    beginTime();
    editNumber("Hour", g_hour, 0, 23, onHour);
}

////////////////////////////////////////////////////////////////////////////////
// The time zone: the regions, then the places of a region (PAGE_ID_SELECT_TIME_ZONE)

struct TimeZoneItem {
    // the time zone, or the region with "/" at the end
    std::string id;
    std::string label;
};

static std::vector<std::string> g_timeZones;
// "" while the regions are shown, e.g. "Europe/"
static std::string g_timeZoneRegion;
static std::vector<TimeZoneItem> g_timeZoneItems;
static uint32_t g_timeZonePosition;
// columns and rows of the Grid widget of the page
static const uint32_t TIME_ZONE_COLUMNS = 2;
static const uint32_t TIME_ZONE_ROWS = 6;

static std::string getPlaceLabel(const std::string &text) {
    std::string label = text;
    std::replace(label.begin(), label.end(), '_', ' ');
    return label;
}

static void showTimeZones(const std::string &region) {
    g_timeZoneRegion = region;
    g_timeZonePosition = 0;
    g_timeZoneItems.clear();
    for (auto &zone : g_timeZones) {
        size_t slash = zone.find('/');
        std::string zoneRegion = slash == std::string::npos ? "" : zone.substr(0, slash + 1);
        if (region.empty()) {
            if (zoneRegion.empty()) {
                // of those without a region only the most useful one (others are
                // old names)
                if (zone == "UTC") {
                    g_timeZoneItems.push_back({ zone, zone });
                }
            } else if (zoneRegion != "Etc/") {
                bool found = false;
                for (auto &item : g_timeZoneItems) {
                    found = found || item.id == zoneRegion;
                }
                if (!found) {
                    g_timeZoneItems.push_back({ zoneRegion, zone.substr(0, slash) });
                }
            }
        } else if (zoneRegion == region) {
            g_timeZoneItems.push_back({ zone, getPlaceLabel(zone.substr(slash + 1)) });
        }
    }
}

static const TimeZoneItem *getTimeZoneItem(const WidgetCursor &widgetCursor) {
    int i = widgetCursor.cursor;
    return i >= 0 && i < (int)g_timeZoneItems.size() ? &g_timeZoneItems[i] : nullptr;
}

static void onTimeZones(const std::string &error, const os_settings::Request &values) {
    hideProgressPage();
    g_timeZones.clear();
    for (auto &item : values) {
        if (item.first == "time_zone") {
            g_timeZones.push_back(item.second);
        }
    }
    if (g_timeZones.empty()) {
        g_deviceAppContext.errorMessage("The time zones can't be read.");
        return;
    }
    std::sort(g_timeZones.begin(), g_timeZones.end());
    showTimeZones("");
    pushPage(PAGE_ID_SELECT_TIME_ZONE);
}

void action_date_time_select_time_zone() {
    if (os_settings::start({ { "action", "time_zones" } }, onTimeZones)) {
        showProgressPageWithoutAbort("Please wait ...");
    }
}

void action_time_zone_select() {
    auto item = getTimeZoneItem(getFoundWidgetAtDown());
    if (!item) {
        return;
    }
    std::string id = item->id;
    if (id.back() == '/') {
        showTimeZones(id);
    } else {
        popPage();
        setOsSettings({ { "action", "set_time_zone" }, { "time_zone", id } }, datetime::updateTimeZone);
    }
}

void action_time_zone_back() {
    if (g_timeZoneRegion.empty()) {
        popPage();
    } else {
        showTimeZones("");
    }
}

void data_time_zone_items(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    uint32_t size = (uint32_t)g_timeZoneItems.size();
    if (operation == DATA_OPERATION_COUNT) {
        value = (int)size;
    } else if (operation == DATA_OPERATION_YT_DATA_GET_SIZE) {
        value = Value(size, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION) {
        value = Value(g_timeZonePosition, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_SET_POSITION) {
        uint32_t pageSize = TIME_ZONE_COLUMNS * TIME_ZONE_ROWS;
        uint32_t lines = (size + TIME_ZONE_COLUMNS - 1) / TIME_ZONE_COLUMNS * TIME_ZONE_COLUMNS;
        uint32_t max = lines > pageSize ? lines - pageSize : 0;
        g_timeZonePosition = std::min(value.getUInt32(), max) / TIME_ZONE_COLUMNS * TIME_ZONE_COLUMNS;
    } else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION_INCREMENT) {
        value = Value(TIME_ZONE_COLUMNS, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_PAGE_SIZE) {
        value = Value(TIME_ZONE_COLUMNS * TIME_ZONE_ROWS, VALUE_TYPE_UINT32);
    }
}

void data_time_zone_item_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto item = getTimeZoneItem(widgetCursor);
        if (item) {
            value = Value::makeStringRef(item->label.c_str(), -1, 0x2d51c7a1);
        }
    }
}

// the time zone of the unit, or its region
void data_time_zone_item_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto item = getTimeZoneItem(widgetCursor);
        os_settings::Status status;
        os_settings::getStatus(status);
        value = item && (item->id.back() == '/' ? status.timeZone.compare(0, item->id.size(), item->id) == 0 : status.timeZone == item->id) ? 1 : 0;
    }
}

void data_time_zone_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        std::string title = "Time zone";
        if (!g_timeZoneRegion.empty()) {
            title += " - " + g_timeZoneRegion.substr(0, g_timeZoneRegion.size() - 1);
        }
        value = Value::makeStringRef(title.c_str(), -1, 0x2d51c7a2);
    }
}

} // namespace gui
} // namespace eez
