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

#include <string>

// The update of BB3+ itself, of its Debian packages (packaging/README.md). BB3+ has
// no rights to install packages: it starts the system service
// bb3-plus-update@<action>.service and reads the status file the service writes
// (packaging/bb3-plus/update). The actions are check, download, install, rollback.
//
// The installation: the service takes a lock and sets the state "installing", BB3+
// sees it, does its shutdown (outputs off, profile 0 saved) and ends as with
// SYSTem:REStart. Its own service starts it again and waits for the lock, so the new
// BB3+ starts after the installation, or the old one if it failed.
//
// The environment variables EEZ_BB3_UPDATE_COMMAND (a command, the action is
// appended) and EEZ_BB3_UPDATE_STATUS (the status file) replace the service, for the
// tests in the simulator. Without them the simulator has no update.

namespace eez {
namespace software_update {

enum State {
    // BB3+ isn't installed from a package
    STATE_NOT_SUPPORTED,
    STATE_IDLE,
    STATE_CHECKING,
    STATE_DOWNLOADING,
    STATE_INSTALLING,
    STATE_FAILED
};

struct Status {
    State state = STATE_NOT_SUPPORTED;
    // the version of the program that runs
    std::string running;
    // a newer version in the repository, "" if none
    std::string available;
    // the version to go back to, "" if none
    std::string previous;
    // the available version is downloaded
    bool isDownloaded = false;
    // bytes to download
    uint32_t size = 0;
    // of the state, 0 - 100, -1 if none
    int progress = -1;
    // the error in the state STATE_FAILED
    std::string message;
    // another version is installed than the one that runs (e.g. with the update
    // tool of the desktop): BB3+ has to be restarted
    bool needsRestart = false;
    // seconds (UTC, from 1970) of the last check or installation, 0 if none
    uint32_t checkTime = 0;
    // false if the last check found no package source of BB3+: it is updated by hand, with
    // the packages of a release (not an error)
    bool hasSource = true;
};

Status getStatus();

// False if an action is running, or the update is not supported. The action runs in
// the background, see getStatus.
bool check();
// askToInstall: the question to install it is shown after the download
bool download(bool askToInstall);
// The available version, or the previous version. The outputs are switched off and
// BB3+ is restarted.
bool install();
bool rollback();

// Every second, in the background thread: the daily check (persist_conf,
// updateCheckEnabled), the messages on the display.
void tick();

} // namespace software_update
} // namespace eez
