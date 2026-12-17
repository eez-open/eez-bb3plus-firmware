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

#pragma once

#include <stdint.h>
#include <stdlib.h>

#include <bb3/firmware.h>
#include <bb3/profile.h>

#include <eez/gui/gui.h>

namespace eez {
namespace scripting {

enum State {
    STATE_IDLE,
    STATE_STARTING,
    STATE_EXECUTING,
    STATE_STOPPING
};

extern State g_state;

// The path and the file name of the running script, an empty string when no
// script runs. From any thread: the caller gets a copy, the script ends in the
// background thread.
void getScriptPath(char *filePath, size_t size);
void getScriptName(char *fileName, size_t size);

// Starts a script: an app (.app) or a script of a plugin (script-plugin.h).
// err is nullptr: an error goes to the error queue.
bool startScript(const char *filePath, int *err = nullptr);
bool stopScript(int *err = nullptr);
inline bool isIdle() { return g_state == STATE_IDLE; }

// Background thread, BACKGROUND_MESSAGE_SCRIPT_LOAD: loads the script
// startScript was given.
bool loadScript(int *err);
// Background thread, BACKGROUND_MESSAGE_SCRIPT_ENDED: the script of a plugin
// has ended.
void onPluginScriptEnded(uint32_t scriptIndex);
// The shutdown: stops the script of a plugin and waits a few seconds for it.
void shutdown();

// The GUI of the running script: the pages of an app, the GUI a plugin script
// opened. A user switch, the Home button or another shown page stack (a page
// swipe) hides it (gui/user_switches.cpp, gui/app_context.cpp), the script runs
// on in the background; its stack shown again or Scripts in the main menu
// shows it again. GUI thread.
// True if the active page is a page of the GUI.
bool isGuiActive();
// True if the GUI of the running script is open but hidden: its pages are not
// on a page stack or the stack is not shown.
bool hasHiddenGui();
// The page is of the hidden GUI.
bool isHiddenGuiPage(int pageId);
// The GUI of the page (the active page) is hidden, if the script allows it:
// called before its pages go off the page stack or the stack is hidden.
void hideGui(int pageId);
void hideGui();
// The stack with the page of the hidden GUI on its top is shown again.
void unhideGui(int pageId);
// Shows the hidden GUI again (Scripts in the main menu, the Scripts page): the
// page it showed last, the Scripts page under it. Its pages on a stack that is
// not shown are closed.
void showGui();
// ShowPage in the flow of the external assets, none of their pages on the
// shown stack: a hidden GUI of them is shown again by the flow, its pages on a
// stack that is not shown are closed.
void showGuiByFlow(Assets *assets);

// SCRipt:BACKground: the running script lets the user hide its GUI (true
// when it starts)
extern bool g_backgroundAllowed;

bool isFlowRunning();
void executeFlowAction(const gui::WidgetCursor &widgetCursor, int16_t actionId, void *param);
void dataOperation(int16_t dataId, gui::DataOperationEnum operation, const gui::WidgetCursor &widgetCursor, Value &value);

void resetSettings();

bool isAutoStartEnabled();
void autoStart();

void resetProfileParameters(profile::Parameters &profileParams);
void getProfileParameters(profile::Parameters &profileParams);
void setProfileParameters(const profile::Parameters &profileParams);
bool writeProfileProperties(profile::WriteContext &ctx, const profile::Parameters &profileParams);
bool readProfileProperties(profile::ReadContext &ctx, profile::Parameters &profileParams);

} // scripting
} // eez
