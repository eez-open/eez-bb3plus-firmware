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

#include <bb3/firmware.h>
#include <bb3/debug_log.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/file_manager.h>

#include <bb3/scripting/auto_start.h>
#include <bb3/scripting/flow.h>
#include <bb3/scripting/scripting.h>
#include <bb3/scripting/profile_parameters.h>

#include <bb3/gui/document.h>
#include <bb3/scpi/scpi.h>

namespace eez {
namespace scripting {

State g_state;
char *g_scriptPath;

////////////////////////////////////////////////////////////////////////////////

void setStateIdle() {
	g_state = STATE_IDLE;

	autoStartCleanup();

	if (g_scriptPath) {
		free(g_scriptPath);
		g_scriptPath = nullptr;
	}


	sendMessageToGuiThread(eez::gui::GUI_QUEUE_MESSAGE_UNLOAD_SCRIPT_EXTERNAL_ASSETS);
}

bool startScript(const char *filePath, int *err) {
	// MicroPython is not ported to BB3+, only apps (.app) run
	if (endsWithNoCase(filePath, ".py")) {
		if (err) {
			*err = SCPI_ERROR_MICROPYTHON_NOT_SUPPORTED;
		} else {
			scpi::generateError(SCPI_ERROR_MICROPYTHON_NOT_SUPPORTED);
		}
		return false;
	}

	if (g_state == STATE_IDLE) {
		g_state = STATE_EXECUTING;

		int localErr = SCPI_ERROR_NO_ERROR;
		if (!err) {
			err = &localErr;
		}

		auto scriptPathSize = strlen(filePath) + 1;
		g_scriptPath = (char *)alloc(scriptPathSize, 0xc4b6e523);
		if (g_scriptPath) {
			stringCopy(g_scriptPath, scriptPathSize, filePath);

			*err = SCPI_ERROR_NO_ERROR;

			if (isBackgroundThread()) {
				loadFlowScript(err);
			} else {
				sendMessageToBackgroundThread(BACKGROUND_MESSAGE_SCRIPT_LOAD);
				*err = SCPI_ERROR_NO_ERROR;
			}

			if (*err == SCPI_ERROR_NO_ERROR && !isAutoScriptRunning()) {
				gui::showAsyncOperationInProgress();
			}
		} else {
			*err = SCPI_ERROR_OUT_OF_DEVICE_MEMORY;
		}

		return *err == SCPI_ERROR_NO_ERROR;
	}

	if (err) {
		*err = SCPI_ERROR_SCRIPT_ENGINE_ALREADY_RUNNING;
	}

	return false;
}

void doStopScript() {
	g_state = STATE_STOPPING;

	if (isFlowRunning()) {
		stopFlowScript();
	}

	gui::hideAsyncOperationInProgress();
	gui::clearTextMessage();

	char scriptName[64];
	getFileName(g_scriptPath, scriptName, sizeof(scriptName));
	DebugLogInfo(debug_log::LEVEL_BASIC, "script", "Script stopped: %s", scriptName);

	setStateIdle();

	refreshScreen();
}

bool stopScript(int *err) {
	if (g_state == STATE_EXECUTING) {
		if (!isBackgroundThread()) {
			sendMessageToBackgroundThread(BACKGROUND_MESSAGE_SCRIPT_STOP);
			return true;
		}

		doStopScript();

		return true;
	}
	
	if (err) {
		*err = SCPI_ERROR_EXECUTION_ERROR;
	}
	return false;
}

} // scripting

namespace gui {

using namespace ::eez::scripting;

void data_sys_settings_scripting_auto_start_script(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
        if (g_scriptingParameters.autoStartScript[0]) {
            static char g_fileName[MAX_PATH_LENGTH + 1];
            getFileName(g_scriptingParameters.autoStartScript, g_fileName, sizeof(g_fileName));
            value = Value(g_scriptParametersVersion, g_fileName);
        } else {
            value = "<not selected>";
        }
	}
}

void data_sys_settings_scripting_auto_start_script_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = g_scriptingParameters.autoStartScript[0] ? 1 : 0;
	}
}

// the Confirmation required switch of the scripting settings sets it
void data_sys_settings_scripting_auto_start_confirmation(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = g_scriptingParameters.options.autoStartConfirmation ? 1 : 0;
	} else if (operation == DATA_OPERATION_SET) {
		g_scriptingParameters.options.autoStartConfirmation = value.getInt() != 0;
		g_scriptParametersVersion++;
	}
}

void action_show_sys_settings_scripting() {
	pushPage(PAGE_ID_SYS_SETTINGS_SCRIPTING);
}

void onAutoStartScriptFileSelected(const char *filePath) {
	stringCopy(g_scriptingParameters.autoStartScript, sizeof(g_scriptingParameters.autoStartScript), filePath);
	g_scriptParametersVersion++;
}

void action_sys_settings_scripting_select_auto_start_script() {
	browseForFile(
		"Select auto start script",
		"/Scripts", 
		FILE_TYPE_APP,
		file_manager::DIALOG_TYPE_OPEN,
		onAutoStartScriptFileSelected,
		nullptr,
		[] (FileType type) {
			return type == FILE_TYPE_APP;
		}
	);
}

void action_sys_settings_scripting_clear_auto_start_script() {
	g_scriptingParameters.autoStartScript[0] = 0;
	g_scriptParametersVersion++;
}

// the running script (the overlay, the dlog view)
void data_script_is_started(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = scripting::isIdle() ? 0 : 1;
    }
}

void data_script_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        // get script file name
        const char *p = scripting::g_scriptPath + strlen(scripting::g_scriptPath) - 1;
        while (p >= scripting::g_scriptPath && *p != '/' && *p != '\\') {
            p--;
        }
        value = p + 1;
    }
}

} // gui
} // eez
