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

#include <eez/flow/hooks.h>
#include <eez/flow/components.h>
#include <eez/flow/flow.h>
#include <eez/flow/private.h>
#include <eez/flow/debugger.h>
#include <eez/flow/components/show_page.h>

#include <bb3/module/module.h>
#include <bb3/assets.h>
#include <bb3/debug_log.h>
#include <bb3/hmi.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/keypad.h>
#include <bb3/gui/document.h>
#include <bb3/scripting/scripting.h>
#include <bb3/scripting/flow.h>
#include <bb3/scripting/script_gui.h>
#include <bb3/flow/flow.h>

namespace eez {

namespace flow {

// the hooks of the flow (eez/flow/hooks.h), registered in init()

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


// ShowPage in the flow of a module (external assets): the page id is the
// index of the page in the module assets, it is converted to the external page
// id and pushed (the module pages go back with show_previous_page), the mode
// of the component is not used. If the page is already on the stack, the
// pages above it are popped.
// For a module, its slot is selected (e.g. for the native variables of the
// selected slot), the page can be shown from the slot view of the main page.
// The pages of an app are shown the same way.
// ShowPage in the BB3+ flows uses the mode of the component (Replace, Push or
// Set).
static void executeShowPageComponent(FlowState *flowState, unsigned componentIndex) {
    auto component = (ShowPageActionComponent *)flowState->flow->components[componentIndex];

    if (flowState->assets->external) {
        int pageId = component->page < 0 ? -component->page : component->page;
        int externalPageId = getExternalAssetsPageId(flowState->assets, pageId);
        if (externalPageId != EEZ_PAGE_ID_NONE) {
            // Module::boot sets reserved to the slot index
            if (flowState->assets->reserved < NUM_SLOTS) {
                hmi::selectSlot(flowState->assets->reserved);
            }
            auto &appContext = gui::g_deviceAppContext;
            if (appContext.isPageOnStack(externalPageId)) {
                while (appContext.getActivePageId() != externalPageId) {
                    appContext.popPage();
                }
            } else {
                if (!appContext.isExternalPageOnStack(flowState->assets)) {
                    // a script GUI in the background appears again
                    scripting::scriptGuiShowAgainByFlow(flowState->assets);
                }
                appContext.pushPage(externalPageId);
            }
        }
    } else if (component->mode == SHOW_PAGE_MODE_PUSH) {
        pushPageHook(component->page);
    } else if (component->mode == SHOW_PAGE_MODE_SET) {
        setPageHook(component->page);
    } else {
        replacePageHook(component->page, 0, 0, 0);
    }

    propagateValueThroughSeqout(flowState, componentIndex);
}

static void setFlowStateError(FlowState *flowState) {
    flowState->error = true;
    for (FlowState *child = flowState->firstChild; child; child = child->nextSibling) {
        setFlowStateError(child);
    }
}

// The flow states of the assets can be inside the flow states of other assets:
// the slot views of the modules are user widgets in the BB3+ pages.
static void setFlowStatesError(FlowState *firstFlowState, Assets *assets) {
    for (FlowState *flowState = firstFlowState; flowState; flowState = flowState->nextSibling) {
        if (flowState->assets == assets) {
            setFlowStateError(flowState);
        } else {
            setFlowStatesError(flowState->firstChild, assets);
        }
    }
}

void setExternalFlowError(Assets *assets) {
    setFlowStatesError(g_firstFlowState, assets);
}

void stopExternalFlow(Assets *assets) {
    setExternalFlowError(assets);
    stop(assets);
}

// The framework calls stopScriptHook right after onFlowErrorHook, without the
// flow state. An error in the flow of a module stops only that module
// (modules::onFlowError), the app script keeps running. Any other error is
// an error of the app script, it stops the app.
static bool g_moduleFlowError;

static void flowError(FlowState *flowState, int componentIndex, const char *errorMessage) {
    g_moduleFlowError = modules::onFlowError(flowState->assets, errorMessage);
    if (!g_moduleFlowError) {
        scripting::onFlowError(errorMessage);
    }
}

static void onStopScript() {
    if (g_moduleFlowError) {
        g_moduleFlowError = false;
        return;
    }
    stopScript();
}

// A native action called by the flow of external assets: a module action of
// a module flow, or a native action of the GUI of a script
static bool executeExternalNativeAction(FlowState *flowState, int nativeActionIndex, const Value &inputValue) {
    return modules::executeModuleAction(flowState->assets, nativeActionIndex, inputValue) ||
        scripting::scriptGuiExecuteNativeAction(flowState, nativeActionIndex);
}

// Log component, with the slot if it is in the flow of a module
static void flowLogInfo(FlowState *flowState, unsigned componentIndex, const char *message) {
    if (DebugLogEnabled(debug_log::LEVEL_BASIC)) {
        debug_log::message(debug_log::LEVEL_BASIC, "flow", "info", modules::findModuleSlot(flowState->assets), "%s", message);
    }
}

void init() {
    replacePageHook = replacePage;
    showKeyboardHook = showKeyboard;
    showKeypadHook = showKeypad;
    stopScriptHook = onStopScript;
    onFlowErrorHook = flowError;
    logInfoHook = flowLogInfo;

    scpiComponentInitHook = scpiComponentInit;
    registerComponent(defs_v3::COMPONENT_TYPE_SCPI_ACTION, executeScpiComponent);
    registerComponent(defs_v3::COMPONENT_TYPE_SHOW_PAGE_ACTION, executeShowPageComponent);

    // the flow debugger sees only the flows of the running app, not the flows
    // of the BB3+ GUI and of the modules (scripting::startFlowScript)
    setDebuggedAssets(nullptr);

    startToDebuggerMessageHook = startToDebuggerMessage;
    writeDebuggerBufferHook = writeDebuggerBuffer;
    finishToDebuggerMessageHook = finishToDebuggerMessage;
    onDebuggerInputAvailableHook = onDebuggerInputAvailable;

    getModuleFieldHook = modules::getModuleField;
    setModuleFieldHook = modules::setModuleField;
    getModuleFieldYtHistoryHook = modules::getModuleFieldYtHistory;

    // the module actions of the module flows and the native actions of the
    // GUI of a script
    executeExternalNativeActionHook = executeExternalNativeAction;
}

} // namespace flow
} // namespace eez
