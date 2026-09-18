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

#include <bb3/firmware.h>
#include <bb3/persist_conf.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/keypad.h>
#include <bb3/gui/password.h>

#include <scpi/scpi.h>

namespace eez {
namespace gui {

static void (*g_checkPasswordOkCallback)();
static persist_conf::PasswordType g_passwordType;
static char g_newPassword[PASSWORD_MAX_LENGTH + 1];

////////////////////////////////////////////////////////////////////////////////

static void checkPasswordOkCallback(char *text) {
    if (persist_conf::checkPassword(g_passwordType, text, strlen(text))) {
        g_checkPasswordOkCallback();
    } else {
        // entered password doesn't match,
        popPage();
		g_deviceAppContext.errorMessage("Invalid password!");
    }
}

static void checkPassword(const char *label, void (*ok)()) {
    g_checkPasswordOkCallback = ok;
    startTextKeypad(label, 0, 0, PASSWORD_MAX_LENGTH, true, checkPasswordOkCallback, popPage);
}

////////////////////////////////////////////////////////////////////////////////

static void onRetypeNewPasswordOk(char *text) {
    size_t textLen = strlen(text);
    if (strlen(g_newPassword) != textLen || strncmp(g_newPassword, text, textLen) != 0) {
        // retyped new password doesn't match
        popPage();
		g_deviceAppContext.errorMessage("Password doesn't match!");
        return;
    }

    persist_conf::changePassword(g_passwordType, g_newPassword, strlen(g_newPassword));

    popPage();
}

static void onNewPasswordOk(char *text) {
    int textLength = (int)strlen(text);

    int16_t err;
    if (!persist_conf::isPasswordValid(text, textLength, err)) {
        // invalid password (too short or too long), return to keypad
        if (err == SCPI_ERROR_PASSWORD_TOO_SHORT) {
			g_deviceAppContext.errorMessage("Password too short!");
        } else {
			g_deviceAppContext.errorMessage("Password too long!");
        }
        return;
    }

    stringCopy(g_newPassword, sizeof(g_newPassword), text);
    startTextKeypadWithReplacePage("Retype new password: ", 0, 0, PASSWORD_MAX_LENGTH, true, onRetypeNewPasswordOk, popPage);
}

static void onOldPasswordOk() {
    startTextKeypadWithReplacePage("New password: ", 0, 0, PASSWORD_MAX_LENGTH, true, onNewPasswordOk, popPage);
}

static void editPassword(persist_conf::PasswordType passwordType) {
    g_passwordType = passwordType;

    if (persist_conf::isPasswordSet(passwordType)) {
        checkPassword("Current password: ", onOldPasswordOk);
    } else {
        startTextKeypad("New password: ", 0, 0, PASSWORD_MAX_LENGTH, true, onNewPasswordOk, popPage);
    }
}

////////////////////////////////////////////////////////////////////////////////

void checkPassword(const char *label, persist_conf::PasswordType passwordType, void (*ok)()) {
    if (!persist_conf::isPasswordSet(passwordType)) {
        ok();
    } else {
        g_passwordType = passwordType;
        checkPassword(label, ok);
    }
}

void editSystemPassword() {
    editPassword(persist_conf::PASSWORD_TYPE_SYSTEM);
}

void editCalibrationPassword() {
    editPassword(persist_conf::PASSWORD_TYPE_CALIBRATION);
}

} // namespace gui
} // namespace eez
