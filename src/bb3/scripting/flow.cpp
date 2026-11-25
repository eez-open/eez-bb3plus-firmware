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

#include <bb3/assets.h>
#include <bb3/debug_log.h>
#include <bb3/event_queue.h>

#include <bb3/gui/app_context.h>

#include <bb3/scripting/scripting.h>
#include <bb3/scripting/flow.h>
#include <bb3/scripting/internal.h>

#include <bb3/gui/keypad.h>

#include <eez/flow/flow.h>
#include <eez/flow/debugger.h>

#include <bb3/gui/document.h>
#include <bb3/scpi/scpi.h>

namespace eez {
namespace scripting {

bool loadFlowScript(int *err) {
	int localErr = SCPI_ERROR_NO_ERROR;
	if (!err) {
		err = &localErr;
	}

	char scriptPath[MAX_PATH_LENGTH + 1];
	getScriptPath(scriptPath, sizeof(scriptPath));
	if (!eez::loadScriptExternalAssets(scriptPath, err)) {
		char scriptName[64];
		getFileName(scriptPath, scriptName, sizeof(scriptName));
		DebugLogError(debug_log::LEVEL_BASIC, "flow", "App error: %s", scriptName);

		afterScriptCleanup(true);
		setStateIdle();

		if (err == &localErr) {
			scpi::generateError(*err);
		}

		return false;
	}

	startFlowScript();

	return true;
}

// the file name of the running app, for the messages (the script path is
// cleared in the background thread while the GUI thread can still report
// errors)
static char g_appName[64];
static bool g_flowErrorReported;

void startFlowScript() {
	if (!isGuiThread()) {
		sendMessageToGuiThread(eez::gui::GUI_QUEUE_MESSAGE_FLOW_START);
		return;
	}

	getScriptName(g_appName, sizeof(g_appName));
	g_flowErrorReported = false;
	DebugLogInfo(debug_log::LEVEL_BASIC, "flow", "App started: %s", g_appName);

    afterScriptCleanup(false);

	// the flow debugger of EEZ Studio debugs the app
	flow::setDebuggedAssets(g_scriptExternalAssets);
	flow::start(g_scriptExternalAssets);

	gui::g_deviceAppContext.dialogOpen(nullptr);
}

void stopFlowScript() {
	if (!isGuiThread()) {
		sendMessageToGuiThread(eez::gui::GUI_QUEUE_MESSAGE_FLOW_STOP);
		sleepMs(0);
		return;
	}

	gui::hideAsyncOperationInProgress();
	gui::clearTextMessage();
	flow::stop(g_scriptExternalAssets);
	flow::setDebuggedAssets(nullptr);

	unloadScriptExternalAssets();
}

// An uncaught error in the flow of the app: the framework stops the app right
// after this (stopScriptHook). The error goes to the debug log and to the
// event queue, the event queue shows it in a toast. Only the first error is
// reported: an error in the expression of a widget repeats in every frame
// until the app is stopped.
void onFlowError(const char *errorMessage) {
	if (g_flowErrorReported) {
		return;
	}
	g_flowErrorReported = true;

	char message[256];
	stringCopy(message, sizeof(message), errorMessage);
	// some messages end with a new line
	size_t length = strlen(message);
	while (length > 0 && (message[length - 1] == '\n' || message[length - 1] == '\r')) {
		message[--length] = 0;
	}

	DebugLogError(debug_log::LEVEL_BASIC, "flow", "App error: %s: %s", g_appName, message);

	char text[event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
	stringCopy(text, sizeof(text), "App error: ");
	stringAppendString(text, sizeof(text), message);
	event_queue::pushModuleEvent(event_queue::EVENT_TYPE_ERROR, text);
}

////////////////////////////////////////////////////////////////////////////////

// param: the event data of the widget (the selected index of a DropDownList)
void executeFlowAction(const WidgetCursor &widgetCursor, int16_t actionId, void *param) {
	if (isFlowRunning()) {
		flow::executeFlowAction(widgetCursor, actionId, param);
	}
}

////////////////////////////////////////////////////////////////////////////////

bool isFlowRunning() {
	return !flow::isFlowStopped();
}

void dataOperation(int16_t dataId, DataOperationEnum operation, const gui::WidgetCursor &widgetCursor, Value &value) {
	if (isFlowRunning()) {
		flow::dataOperation(dataId, operation, widgetCursor, value);
	}
}

} // scripting

} // eez
