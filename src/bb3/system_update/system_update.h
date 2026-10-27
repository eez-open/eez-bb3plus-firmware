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

#include <string>

// System update: uploads a new firmware to a module MCU or to SYSMCU, from a
// .hex or .bin file in the storage (the Updates folder). The page
// system_update (Settings, System information) starts it, see
// system_update_gui.cpp. The upload itself is the platform part
// (bb3/platform/firmware_upload.h).
//
// The update runs in its own thread, in these steps:
//
//   1. profile 0 is saved, if it is the auto recall profile; the auto save
//      of profile 0 is frozen from now on
//   2. the modules are reset: all outputs off, trigger and data logging
//      aborted, *RST and sync to every module
//   3. the communication with the modules is stopped: no frames, the
//      devices of the links closed, the slots of the started modules in
//      error
//   4. the firmware is uploaded
//   5. module: the communication with the modules starts again (resync). If
//      the new firmware of the module has other assets (module fields, GUI)
//      than BB3+ read at the boot, its slot stays stopped until BB3+ is
//      restarted, BB3+ would use the old ones.
//      SYSMCU: nothing more, the SYSMCU bootloader installs the firmware at
//      the next power up, so BB3+ must be shut down.
//   6. profile 0 is recalled (if saved in the step 1), the auto save of
//      profile 0 continues
//
// If the upload of the SYSMCU firmware fails the steps 5 and 6 are done.

namespace eez {
namespace system_update {

// the target of the update: the slot index of a module or SYSMCU
static const int TARGET_SYSMCU = -1;

enum State {
    STATE_IDLE,
    STATE_RUNNING,
    STATE_SUCCEEDED,
    STATE_FAILED
};

// What happens after the update finished.
enum FinishAction {
    FINISH_ACTION_NONE,
    // SYSMCU firmware staged, it is installed at the next power up
    FINISH_ACTION_SHUTDOWN,
    // the module firmware has other assets than BB3+ uses
    FINISH_ACTION_RESTART
};

struct Status {
    State state = STATE_IDLE;
    int target = TARGET_SYSMCU;
    // "Slot 1: DCP405+", "SYSMCU"
    std::string targetName;
    // the name of the firmware file, without the folder
    std::string fileName;
    // the current step, or the result when finished
    std::string step;
    // progress of the current step 0 - 100, -1 if the step has none
    int progress = -1;
    FinishAction finishAction = FINISH_ACTION_NONE;
};

// "Slot 1: DCP405+" or "SYSMCU"
std::string getTargetName(int target);

// the name of the file without the folder
const char *getFileName(const char *filePath);

// What the firmware file is, and whether it is for the target. description is
// the one of the firmware in the file ("no description" if it has none). False
// with the reason in error: the file can't be read, or it is the firmware of
// something else (not checked in the developer mode, persist_conf). With
// isHostPath the path is of the operating system (firmware_list.h), not of the
// storage.
bool checkFile(int target, const char *filePath, bool isHostPath, std::string &description, std::string &error);

// Starts the update of the target with the firmware file, in its own
// thread. False if an update is running.
bool start(int target, const char *filePath, bool isHostPath = false);

Status getStatus();

// The update is not finished.
bool isRunning();

// After the update finished: back to STATE_IDLE.
void clear();

} // namespace system_update

namespace gui {

// After the welcome page: the page system_update in the safe mode, a message if
// a module needs a firmware update (system_update_gui.cpp).
void showSystemUpdateMessages();

// The question to install the downloaded BB3+ (software_update.h).
void askToInstallUpdate();

} // namespace gui
} // namespace eez
