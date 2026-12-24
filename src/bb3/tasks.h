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

#include <eez/core/os.h>
#include <bb3/system.h>

// The BB3+ threads with a message queue. The GUI thread is in the framework
// (eez/gui/thread.h). The module links, the Ethernet sockets and the debug log
// have their own threads.
//
//   control     tick() every 0.5 ms (modules, power channels, triggers, dlog
//               recording, IO pins, temperature) and the messages that change
//               the state of the instrument (power, *RST, triggers, recall)
//   background  file work (dlog files, profiles, lists, screenshots, file
//               manager, apps), sound, event queue and the 1 s ticks
//   SCPI        the SCPI input from serial, Ethernet and UART and the SCPI
//               commands of the flow and of the scripts
//
// A script of a script language plugin runs in its own thread
// (scripting/plugin_script.h).

namespace eez {

enum ControlThreadMessage {
    CONTROL_MESSAGE_CHANGE_POWER_STATE,
    CONTROL_MESSAGE_RESET,
    CONTROL_MESSAGE_TEST,
    CONTROL_MESSAGE_TRIGGER_START_IMMEDIATELY,
    CONTROL_MESSAGE_TRIGGER_ABORT,
    CONTROL_MESSAGE_SHUTDOWN,
    CONTROL_MESSAGE_RECALL_STATE,
    CONTROL_MESSAGE_SLOT_SET_ENABLED,
};

enum BackgroundThreadMessage {
    BACKGROUND_MESSAGE_ETHERNET_CONNECTED,
    BACKGROUND_MESSAGE_SCRIPT_LOAD,
    BACKGROUND_MESSAGE_SCRIPT_STOP,
    // param: the script (scripting/plugin_script.h)
    BACKGROUND_MESSAGE_SCRIPT_ENDED,
    BACKGROUND_MESSAGE_FLOW_FLUSH_TO_DEBUGGER,
    BACKGROUND_MESSAGE_SAVE_LIST,
    BACKGROUND_MESSAGE_DLOG_STATE_TRANSITION,
    BACKGROUND_MESSAGE_DLOG_UPLOAD_FILE,
    BACKGROUND_MESSAGE_ABORT_DOWNLOADING,
    BACKGROUND_MESSAGE_SCREENSHOT,
    BACKGROUND_MESSAGE_FILE_MANAGER_LOAD_DIRECTORY,
    BACKGROUND_MESSAGE_FILE_MANAGER_UPLOAD_FILE,
    BACKGROUND_MESSAGE_FILE_MANAGER_OPEN_IMAGE_FILE,
    BACKGROUND_MESSAGE_FILE_MANAGER_DELETE_FILE,
    BACKGROUND_MESSAGE_FILE_MANAGER_RENAME_FILE,
    BACKGROUND_MESSAGE_SCRIPTS_LOAD,
    BACKGROUND_MESSAGE_SHUTDOWN,
    BACKGROUND_MESSAGE_PROFILE_SAVE,
    BACKGROUND_MESSAGE_RECALL_PROFILE,
    BACKGROUND_MESSAGE_LOAD_PROFILE,
    BACKGROUND_MESSAGE_USER_PROFILES_PAGE_SAVE,
    BACKGROUND_MESSAGE_USER_PROFILES_PAGE_RECALL,
    BACKGROUND_MESSAGE_USER_PROFILES_PAGE_IMPORT,
    BACKGROUND_MESSAGE_USER_PROFILES_PAGE_EXPORT,
    BACKGROUND_MESSAGE_USER_PROFILES_PAGE_DELETE,
    BACKGROUND_MESSAGE_USER_PROFILES_PAGE_EDIT_NAME,
    BACKGROUND_MESSAGE_SOUND_TICK,
    BACKGROUND_MESSAGE_GENERATE_ERROR,
    BACKGROUND_MESSAGE_AUTO_START_SCRIPT,
    BACKGROUND_MESSAGE_AUTO_RECALL,
    // runs the built-in SCPI command handlers (bb3/scpi/sequencing.h)
    BACKGROUND_MESSAGE_SCPI_RUN_BUILTIN,
};

enum ScpiThreadMessage {
    SCPI_MESSAGE_SERIAL_LINE_STATE_CHANGED,
    // param: the character
    SCPI_MESSAGE_SERIAL_INPUT,
    SCPI_MESSAGE_ETHERNET_CLIENT_CONNECTED,
    SCPI_MESSAGE_ETHERNET_CLIENT_DISCONNECTED,
    SCPI_MESSAGE_ETHERNET_INPUT_AVAILABLE,
    SCPI_MESSAGE_UART_INPUT_AVAILABLE,
    SCPI_MESSAGE_FLOW_EXECUTE,
    // param: the script (scripting/plugin_script.h)
    SCPI_MESSAGE_SCRIPT_EXECUTE,
    // param: the push port connection (bb3/push/push.h)
    SCPI_MESSAGE_PUSH_CLIENT_CONNECTED,
    SCPI_MESSAGE_PUSH_CLIENT_DISCONNECTED,
    SCPI_MESSAGE_PUSH_INPUT_AVAILABLE,
};

// The message queues have no size limit, so sending never waits.

void startControlThread();
bool isControlThread();
// Wakes up the control thread if it is waiting for the next iteration, so it
// handles the event (e.g. finished module exchange) right away. Can be called
// from any thread.
void wakeUpControlThread();
// The message is handled in the calling thread, before this function returns
// (see tasks.cpp).
void sendMessageToControlThread(ControlThreadMessage messageType, uint32_t messageParam = 0);

// While it exists the control thread does nothing: for the changes of what the
// control thread uses (e.g. the power channels) in another thread. Not held
// while waiting for the control thread.
class ControlThreadLock {
public:
    ControlThreadLock();
    ~ControlThreadLock();
    ControlThreadLock(const ControlThreadLock &) = delete;
    ControlThreadLock &operator=(const ControlThreadLock &) = delete;
};

void startBackgroundThread();
bool isBackgroundThread();
// false after BACKGROUND_MESSAGE_SHUTDOWN
bool isBackgroundThreadAlive();
void sendMessageToBackgroundThread(BackgroundThreadMessage messageType, uint32_t messageParam = 0);

void startScpiThread();
void sendMessageToScpiThread(ScpiThreadMessage messageType, uint32_t messageParam = 0);

} // namespace eez
