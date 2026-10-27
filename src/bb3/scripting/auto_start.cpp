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

#include <bb3/gui/app_context.h>
#include <bb3/debug_log.h>

#include <bb3/platform/encoder.h>
#include <bb3/platform/platform.h>

#include <bb3/scripting/scripting.h>
#include <bb3/scripting/flow.h>
#include <bb3/scripting/internal.h>
#include <bb3/scripting/profile_parameters.h>

#include <eez/flow/flow.h>

#include <bb3/gui/document.h>
#include <bb3/storage/storage.h>

namespace eez {
namespace scripting {

static bool g_autoStartConditionIsChecked;
static bool g_autoStartScriptIsRunning;

bool isAutoScriptRunning() {
    return g_autoStartScriptIsRunning;
}

void autoStartCleanup() {
	if (g_autoStartScriptIsRunning) {
		g_autoStartScriptIsRunning = false;
	}
}

bool isAutoStartEnabled() {
    if (platform::isSafeMode()) {
        return false;
    }

	if (!g_autoStartConditionIsChecked) {
	    sendMessageToBackgroundThread(BACKGROUND_MESSAGE_AUTO_START_SCRIPT);
		return true;
	}

	return g_autoStartScriptIsRunning;
}

void doAutoStart() {
	gui::popPage();
    startScript(g_scriptingParameters.autoStartScript);
}

void skipAutoStart() {
	gui::popPage();
	g_autoStartScriptIsRunning = false;
}

// the message of the auto start confirmation dialog, it stays while the
// dialog is shown
static const char *getAutoStartConfirmationMessage() {
	static char text[MAX_PATH_LENGTH + 32];
	char fileName[MAX_PATH_LENGTH + 1];
	getFileName(g_scriptingParameters.autoStartScript, fileName, sizeof(fileName));
	snprintf(text, sizeof(text), "Start \"%s\" script?", fileName);
	return text;
}

void clearAutoStartScript() {
	g_scriptingParameters.autoStartScript[0] = 0;
	int location = persist_conf::getProfileAutoRecallLocation();
	if (location != 0) {
		profile::saveToLocation(location);
	}
}

void autoStart() {
    if (!g_autoStartConditionIsChecked) {
		if (g_scriptingParameters.autoStartScript[0]) {
            while(!g_autoRecallFinished) {
                sleepMs(1);
            }
        
            if (platform::encoder::isButtonPressed()) {
                gui::g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO_AUTO_START_SKIPPED, Value(), clearAutoStartScript, nullptr, nullptr);
			} else {
				if (storage::exists(g_scriptingParameters.autoStartScript, nullptr)) {
					g_autoStartScriptIsRunning = true;
					if (g_scriptingParameters.options.autoStartConfirmation) {
						gui::g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO_AUTO_START, getAutoStartConfirmationMessage(), doAutoStart, skipAutoStart, skipAutoStart);
                    } else {
						startScript(g_scriptingParameters.autoStartScript);
                    }
				} else {
					DebugLogError(debug_log::LEVEL_BASIC, "script", "Auto start script not found");
				}
			}
		}
	
		g_autoStartConditionIsChecked = true;
	}
}

} // scripting
} // eez
