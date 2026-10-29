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
#include <utility>
#include <vector>

// The settings of Linux that can be changed on the display: network, host name, time,
// password of the user, SSH. BB3+ has no rights for it: it sends a request to the socket
// of the system service bb3-plus-settings (packaging/bb3-plus/settings), which checks
// every value. There are no SCPI commands for it.
//
// Without the service (e.g. in the simulator) the settings are only shown. The
// environment variable EEZ_BB3_SETTINGS_COMMAND (a command with the request on the
// standard input) replaces the service, for the tests in the simulator.

namespace eez {
namespace os_settings {

struct Status {
    // the user that runs BB3+
    std::string user;
    bool isPasswordSet = false;
    bool isSshInstalled = false;
    bool isSshOn = false;
    // otherwise only a login with a key is possible
    bool isSshPasswordAllowed = false;

    std::string hostName;

    // the wired network interface, "" if there is none
    std::string networkDevice;
    bool isDhcp = true;
    // the fixed address, 0 if none
    uint32_t address = 0;
    uint32_t subnetMask = 0;
    uint32_t gateway = 0;
    uint32_t dns = 0;

    // e.g. "Europe/Zagreb"
    std::string timeZone;
    bool isNtpOn = false;
    bool isNtpSynchronized = false;
};

bool isSupported();

// Reads the status in the background.
void refresh();
// False if it isn't read yet. While it is asked for, it is read every few seconds.
bool getStatus(Status &status);

// action=... and the parameters
typedef std::vector<std::pair<std::string, std::string>> Request;

// Runs the request in the background, false if another one runs or isn't supported. When
// it has finished, the callback is called in the GUI thread. error is "" if it
// succeeded, values are those of the answer. The status is read again before that.
typedef void (*FinishedCallback)(const std::string &error, const Request &values);
bool start(const Request &request, FinishedCallback callback);

// GUI_QUEUE_MESSAGE_TYPE_OS_SETTINGS_FINISHED
void onFinished();

// the number of the bits of a subnet mask, -1 if it isn't one
int subnetMaskToPrefix(uint32_t subnetMask);

} // namespace os_settings
} // namespace eez
