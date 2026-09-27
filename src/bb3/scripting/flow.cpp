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

#include <bb3/gui/app_context.h>

#include <bb3/scripting/scripting.h>
#include <bb3/scripting/flow.h>
#include <bb3/scripting/internal.h>

#include <bb3/gui/keypad.h>

#include <eez/flow/flow.h>

#include <bb3/gui/document.h>
#include <bb3/scpi/scpi.h>

namespace eez {
namespace scripting {

bool loadFlowScript(int *err) {
	int localErr = SCPI_ERROR_NO_ERROR;
	if (!err) {
		err = &localErr;
	}

	if (!eez::loadScriptExternalAssets(g_scriptPath, err)) {
		char scriptName[64];
		getFileName(g_scriptPath, scriptName, sizeof(scriptName));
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

void startFlowScript() {
	if (!isGuiThread()) {
		sendMessageToGuiThread(eez::gui::GUI_QUEUE_MESSAGE_FLOW_START);
		return;
	}

	char scriptName[64];
	getFileName(g_scriptPath, scriptName, sizeof(scriptName));
	DebugLogInfo(debug_log::LEVEL_BASIC, "flow", "App started: %s", scriptName);

    afterScriptCleanup(false);

	flow::start(g_scriptExternalAssets);

	gui::g_deviceAppContext.dialogOpen(nullptr);
}

void flowTick() {
	if (isFlowRunning() && g_state != STATE_STOPPING) {
		flow::tick();
	}

	freeRetiredScriptAssets();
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

	unloadScriptExternalAssets();
}

////////////////////////////////////////////////////////////////////////////////

void executeFlowAction(const WidgetCursor &widgetCursor, int16_t actionId) {
	if (isFlowRunning()) {
		flow::executeFlowAction(widgetCursor, actionId, nullptr);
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
