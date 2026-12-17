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

// The GUI of a script run by a script language plugin: the .res file of a
// BB3+ Script project (EEZ Studio, assets type 9). The script serves its
// native variables: BB3+ keeps their values in a store per script, from
// which the widgets read them, and gives the script what the user did as
// events (a change, an action, the GUI closed). The description of the
// variables (type, unit, resolution, range, label) is the script metadata in
// the .res (EEZ Studio features/bb3-script, writeBB3ScriptMetadata).
//
// Index: the index of the script (plugin_script.h).

#pragma once

#include <stdint.h>

#include <eez/core/value.h>
#include <eez/flow/flow.h>
#include <eez/gui/data.h>

#include <bb3/scripting/script-plugin.h>

namespace eez {
namespace scripting {

// The host functions (script-plugin.h), the thread of the script.
int scriptGuiOpen(uint32_t index, const char *resPath);
int scriptGuiSet(uint32_t index, const char *name, const bb3_script_value_t *value);
int scriptGuiGet(uint32_t index, const char *name, bb3_script_value_t *value);
int scriptGuiShowPage(uint32_t index, const char *pageName);
void scriptGuiClose(uint32_t index);
// any thread
int scriptGuiWaitEvent(uint32_t index, bb3_script_event_t *event, uint32_t timeoutMs);

// The dialogs (host functions, the thread of the script).
void scriptGuiMessage(uint32_t index, bb3_script_message_type_t type, const char *text);
int scriptGuiConfirm(uint32_t index, uint32_t request, const char *text);
int scriptGuiSelect(uint32_t index, uint32_t request, const char *const *options, uint32_t count, int32_t defaultIndex);
int scriptGuiInputNumber(uint32_t index, uint32_t request, const char *label, const char *unit, double min, double max, double value);
int scriptGuiInputInteger(uint32_t index, uint32_t request, const char *label, int64_t min, int64_t max, int64_t value);
int scriptGuiInputText(uint32_t index, uint32_t request, const char *label, uint32_t minChars, uint32_t maxChars, const char *value);

// At the start and the end of a run: the GUI and the dialog closed, no
// events.
void scriptGuiReset(uint32_t index);

// GUI thread, GUI_QUEUE_MESSAGE_SCRIPT_GUI: shows, changes and closes the
// pages of the GUI as the script asked.
void onScriptGuiMessage(uint32_t index);

// GUI thread, every state managment: a GUI whose pages are no longer on the
// page stack is closed (the closed event), unless the user has hidden it.
void scriptGuiTick();

// GUI thread. The user hides the GUI of a script that runs on in the
// background (scripting::hideGui) and shows it again (scripting::showGui).
// Its pages are taken off the page stack or stay on a stack that is not shown.
// True if the active page is a page of a shown GUI.
bool scriptGuiIsActive();
// True if a page of a shown GUI is on the page stack (maybe under other
// pages).
bool scriptGuiIsOnStack();
// Marks the GUI of the page (the active page or the top page of the stack that
// is no longer shown) hidden, before its pages go off the page stack (they
// don't close it then). False if the page isn't of a shown GUI.
bool scriptGuiHide(int pageId);
// The stack with the page of the hidden GUI on its top is shown again: the GUI
// is no longer hidden. False if the page isn't of a hidden GUI.
bool scriptGuiUnhide(int pageId);
// The page is of a hidden GUI.
bool scriptGuiIsHiddenPage(int pageId);
// True if an open GUI is hidden.
bool scriptGuiHasHidden();
// Pushes the page the hidden GUI showed last (or the one the script showed
// while it was hidden), the Scripts page under it. False if no GUI is hidden.
bool scriptGuiShowHidden();
// ShowPage in the flow of external assets, none of their pages on the shown
// page stack: if they are of a hidden script GUI, it is no longer hidden, its
// pages on another stack are closed (its page goes over the active page,
// leaving it goes back there).
void scriptGuiShowAgainByFlow(Assets *assets);

// GUI thread, the hooks of the external data and actions: true if the widget
// is in the GUI of a script.
bool scriptGuiDataOperation(int16_t dataId, gui::DataOperationEnum operation, const gui::WidgetCursor &widgetCursor, Value &value);
bool scriptGuiExecuteAction(const gui::WidgetCursor &widgetCursor, int16_t actionId);

// GUI thread, flow::executeExternalNativeActionHook: a native action called
// by the flow of a GUI (a widget, CallAction); true if it is of a script.
bool scriptGuiExecuteNativeAction(flow::FlowState *flowState, int nativeActionIndex);

} // namespace scripting
} // namespace eez
