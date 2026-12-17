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

#include <mutex>

#include <bb3/firmware.h>
#include <bb3/assets.h>
#include <bb3/debug_log.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/file_manager.h>
#include <bb3/gui/scripts_page.h>

#include <bb3/scripting/auto_start.h>
#include <bb3/scripting/flow.h>
#include <bb3/scripting/internal.h>
#include <bb3/scripting/plugins.h>
#include <bb3/scripting/plugin_script.h>
#include <bb3/scripting/script_gui.h>
#include <bb3/scripting/scripting.h>
#include <bb3/scripting/profile_parameters.h>

#include <bb3/gui/document.h>
#include <bb3/scpi/scpi.h>

namespace eez {
namespace scripting {

State g_state;
bool g_backgroundAllowed = true;

// The path of the running script. The GUI and the SCPI threads read it while
// the script ends in the background thread: only with the mutex locked.
static std::mutex g_scriptPathMutex;
static char g_scriptPath[MAX_PATH_LENGTH + 1];

// the plugin of the running script, nullptr for an app (.app, an EEZ Flow app
// that runs in BB3+)
static const bb3_script_plugin_t *g_scriptPlugin;

// the user sent the app to the background: its pages are not on the shown
// page stack, g_hiddenAppPageId (an external page id) is the page to show again
static bool g_appGuiHidden;
static int g_hiddenAppPageId;

////////////////////////////////////////////////////////////////////////////////

void getScriptPath(char *filePath, size_t size) {
	std::lock_guard<std::mutex> lock(g_scriptPathMutex);
	stringCopy(filePath, size, g_scriptPath);
}

void getScriptName(char *fileName, size_t size) {
	char scriptPath[MAX_PATH_LENGTH + 1];
	getScriptPath(scriptPath, sizeof(scriptPath));
	getFileName(scriptPath, fileName, (unsigned)size);
}

static void setScriptPath(const char *filePath) {
	std::lock_guard<std::mutex> lock(g_scriptPathMutex);
	stringCopy(g_scriptPath, sizeof(g_scriptPath), filePath);
}

void setStateIdle() {
	g_state = STATE_IDLE;
	g_scriptPlugin = nullptr;
	g_backgroundAllowed = true;
	g_appGuiHidden = false;
	g_hiddenAppPageId = 0;

	autoStartCleanup();

	setScriptPath("");

	sendMessageToGuiThread(eez::gui::GUI_QUEUE_MESSAGE_UNLOAD_SCRIPT_EXTERNAL_ASSETS);
}

// err is nullptr: the error goes to the error queue
static void reportError(int *err, int error) {
	if (err) {
		*err = error;
	} else {
		scpi::generateError(error);
	}
}

static bool loadPluginScript(int *err) {
	int localErr = SCPI_ERROR_NO_ERROR;
	if (!err) {
		err = &localErr;
	}

	char scriptPath[MAX_PATH_LENGTH + 1];
	getScriptPath(scriptPath, sizeof(scriptPath));
	if (!startPluginScript(scriptPath, g_scriptPlugin, err)) {
		setStateIdle();
		if (err == &localErr) {
			scpi::generateError(*err);
		}
		return false;
	}

	return true;
}

bool loadScript(int *err) {
	return g_scriptPlugin ? loadPluginScript(err) : loadFlowScript(err);
}

bool startScript(const char *filePath, int *err) {
	// an app (.app) runs in BB3+, any other script in the plugin of its file
	// extension
	const bb3_script_plugin_t *plugin = nullptr;
	if (!endsWithNoCase(filePath, ".app")) {
		plugin = findPlugin(filePath);
		if (!plugin) {
			reportError(err, SCPI_ERROR_NO_SCRIPT_PLUGIN);
			return false;
		}
	}

	if (g_state != STATE_IDLE) {
		if (err) {
			*err = SCPI_ERROR_SCRIPT_ENGINE_ALREADY_RUNNING;
		}
		return false;
	}

	if (strlen(filePath) > MAX_PATH_LENGTH) {
		reportError(err, SCPI_ERROR_FILE_NAME_ERROR);
		return false;
	}
	setScriptPath(filePath);
	g_scriptPlugin = plugin;
	g_backgroundAllowed = true;
	g_appGuiHidden = false;
	g_hiddenAppPageId = 0;
	g_state = STATE_EXECUTING;

	if (isBackgroundThread()) {
		if (!loadScript(err)) {
			return false;
		}
	} else {
		sendMessageToBackgroundThread(BACKGROUND_MESSAGE_SCRIPT_LOAD);
	}

	// the page of an app is shown when the app is loaded, a plugin script has
	// no page
	if (!plugin && !isAutoScriptRunning()) {
		gui::showAsyncOperationInProgress();
	}

	if (err) {
		*err = SCPI_ERROR_NO_ERROR;
	}
	return true;
}

void onPluginScriptEnded(uint32_t scriptIndex) {
	joinPluginScript(scriptIndex);
	setStateIdle();
	refreshScreen();
}

void shutdown() {
	shutdownPluginScript();
}

void doStopScript() {
	if (g_scriptPlugin) {
		// the script ends in its thread, then onPluginScriptEnded
		g_state = STATE_STOPPING;
		stopPluginScript();
		return;
	}

	g_state = STATE_STOPPING;

	if (isFlowRunning()) {
		stopFlowScript();
	}

	gui::hideAsyncOperationInProgress();
	gui::clearTextMessage();

	char scriptName[64];
	getScriptName(scriptName, sizeof(scriptName));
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

////////////////////////////////////////////////////////////////////////////////
// The GUI of the running script in the background

// a running app (no plugin) with its assets loaded
static bool isAppRunning() {
	return g_state == STATE_EXECUTING && !g_scriptPlugin && g_scriptExternalAssets && isFlowRunning();
}

static bool isAppPage(int pageId) {
	if (pageId >= 0 || !g_scriptExternalAssets) {
		return false;
	}
	Assets *assets = nullptr;
	resolveExternalPageHook(pageId, &assets);
	return assets == g_scriptExternalAssets;
}

bool isGuiActive() {
	if (g_state != STATE_EXECUTING) {
		return false;
	}
	if (g_scriptPlugin) {
		return scriptGuiIsActive();
	}
	return isAppRunning() && isAppPage(gui::getActivePageId());
}

bool hasHiddenGui() {
	if (g_state != STATE_EXECUTING) {
		return false;
	}
	if (g_scriptPlugin) {
		return scriptGuiHasHidden();
	}
	// also when BB3+ took the pages of the app off the stack
	return isAppRunning() && (g_appGuiHidden || !gui::g_deviceAppContext.isExternalPageOnStack());
}

bool isHiddenGuiPage(int pageId) {
	if (g_state != STATE_EXECUTING) {
		return false;
	}
	if (g_scriptPlugin) {
		return scriptGuiIsHiddenPage(pageId);
	}
	return g_appGuiHidden && isAppPage(pageId);
}

static void logGuiState(const char *state) {
	char scriptName[64];
	getScriptName(scriptName, sizeof(scriptName));
	DebugLogInfo(debug_log::LEVEL_BASIC, "script", "Script in the %s: %s", state, scriptName);
}

void hideGui(int pageId) {
	if (g_state != STATE_EXECUTING || !g_backgroundAllowed) {
		return;
	}
	if (g_scriptPlugin) {
		if (!scriptGuiHide(pageId)) {
			return;
		}
	} else if (isAppRunning() && isAppPage(pageId) && !g_appGuiHidden) {
		g_appGuiHidden = true;
		g_hiddenAppPageId = pageId;
	} else {
		return;
	}
	logGuiState("background");
}

void hideGui() {
	hideGui(gui::getActivePageId());
}

void unhideGui(int pageId) {
	if (!isHiddenGuiPage(pageId)) {
		return;
	}
	if (g_scriptPlugin) {
		scriptGuiUnhide(pageId);
	} else {
		g_appGuiHidden = false;
	}
	logGuiState("foreground");
}

void showGui() {
	if (!hasHiddenGui()) {
		return;
	}
	if (g_scriptPlugin) {
		scriptGuiShowHidden();
		return;
	}
	// the page of the app the user hid, its first page if BB3+ took the pages
	// off the stack; its pages left on another stack are closed
	int pageId = isAppPage(g_hiddenAppPageId) ? g_hiddenAppPageId : gui::g_deviceAppContext.getExternalAssetsMainPageId();
	gui::g_deviceAppContext.closeHiddenExternalPages(g_scriptExternalAssets);
	g_appGuiHidden = false;
	gui::scripts_page::pushBeforeScriptGui();
	gui::pushPage(pageId, PAGE_ANIMATION_NONE);
}

void showGuiByFlow(Assets *assets) {
	if (g_state != STATE_EXECUTING) {
		return;
	}
	if (g_scriptPlugin) {
		scriptGuiShowAgainByFlow(assets);
	} else if (assets == g_scriptExternalAssets && g_appGuiHidden) {
		gui::g_deviceAppContext.closeHiddenExternalPages(assets);
		g_appGuiHidden = false;
	}
}

} // scripting

namespace gui {

using namespace ::eez::scripting;

void data_sys_settings_scripting_auto_start_script(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
        if (g_scriptingParameters.autoStartScript[0]) {
            char fileName[MAX_PATH_LENGTH + 1];
            getFileName(g_scriptingParameters.autoStartScript, fileName, sizeof(fileName));
            value = Value::makeStringRef(fileName, -1, 0x4a8c2e17);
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
	}
}

void action_show_sys_settings_scripting() {
	pushPage(PAGE_ID_SYS_SETTINGS_SCRIPTING);
}

void onAutoStartScriptFileSelected(const char *filePath) {
	stringCopy(g_scriptingParameters.autoStartScript, sizeof(g_scriptingParameters.autoStartScript), filePath);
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
			return type == FILE_TYPE_APP || scripting::hasPluginForFileType(type);
		}
	);
}

void action_sys_settings_scripting_clear_auto_start_script() {
	g_scriptingParameters.autoStartScript[0] = 0;
}

// the running script (the main page, the main menu, the dlog view)
void data_script_is_started(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = scripting::isIdle() ? 0 : 1;
    }
}

void data_script_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        // a copy: the script ends in the background thread
        char scriptName[MAX_PATH_LENGTH + 1];
        scripting::getScriptName(scriptName, sizeof(scriptName));
        value = Value::makeStringRef(scriptName, -1, 0x6e41b7d9);
    }
}

} // gui
} // eez
