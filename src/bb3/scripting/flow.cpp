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
#include <bb3/scripting/scpi_context.h>
#include <bb3/scripting/thread.h>

#include <bb3/gui/keypad.h>

#include <eez/flow/flow.h>

#include <bb3/gui/document.h>
#include <bb3/scpi/scpi.h>

namespace eez {
namespace scripting {

bool loadFlowScript(int *err) {
	int localErr = SCPI_RES_OK;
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
}

void stopFlowScript() {
	if (!isGuiThread()) {
		sendMessageToGuiThread(eez::gui::GUI_QUEUE_MESSAGE_FLOW_STOP);
		osDelay(0);
		return;
	}

	gui::hideAsyncOperationInProgress();
	gui::clearTextMessage();
	unloadScriptExternalAssets();

	flow::stop(g_scriptExternalAssets);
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

namespace flow {

bool isFlowRunning() {
	return scripting::isFlowRunning();
}

void replacePage(int16_t pageId, uint32_t animType, uint32_t speed, uint32_t delay) {
	eez::gui::replacePage(pageId);
}

void showKeyboard(Value label, Value initialText, Value minChars, Value maxChars, bool isPassword, void(*onOk)(char *), void(*onCancel)()) {
	eez::gui::startTextKeypad(label.getString(), initialText.getString(), minChars.toInt32(), maxChars.toInt32(), isPassword, onOk, onCancel);
}

void showKeypad(Value label, Value initialValue, Value min, Value max, Unit unit, float precision, void(*onOk)(float), void(*onCancel)()) {
	NumericKeypadOptions options;
	options.pageId = PAGE_ID_NUMERIC_KEYPAD;
	options.min = min.toFloat();
	options.max = max.toFloat();
	options.editValueUnit = unit;
	options.encoderPrecision = precision;
	options.flags.signButtonEnabled = options.min < 0;
	options.flags.dotButtonEnabled = true;

	eez::gui::startNumericKeypad(&eez::gui::g_deviceAppContext, label.getString(), initialValue, options, onOk, nullptr, onCancel);
}

void stopScript() {
	scripting::stopScript();
}

} // flow
} // eez
