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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <atomic>
#include <filesystem>
#include <mutex>
#include <thread>

#if defined(EEZ_PLATFORM_CM5_RASPI)
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#include <eez/core/os.h>
#include <eez/core/util.h>

#include <bb3/debug_log.h>
#include <bb3/gui/app_context.h>

#include <bb3/os_settings/os_settings.h>

namespace eez {
namespace os_settings {

#if defined(EEZ_PLATFORM_CM5_RASPI)
static const char SOCKET_PATH[] = "/run/bb3-plus/settings.sock";
static const int TIMEOUT_S = 60;
#endif

static const uint32_t STATUS_PERIOD_MS = 5000;

static std::mutex g_mutex;

static Status g_status;
static bool g_isStatusKnown;
static uint32_t g_statusTime;

static std::atomic<bool> g_isRunning;
static FinishedCallback g_callback;
static std::string g_error;
static Request g_values;

bool isSupported() {
#if defined(__EMSCRIPTEN__)
    return false;
#else
    if (getenv("EEZ_BB3_SETTINGS_COMMAND")) {
        return true;
    }
#if defined(EEZ_PLATFORM_CM5_RASPI)
    return access(SOCKET_PATH, R_OK | W_OK) == 0;
#else
    return false;
#endif
#endif
}

////////////////////////////////////////////////////////////////////////////////

#if !defined(__EMSCRIPTEN__)

static std::atomic<bool> g_isReadingStatus;

#if defined(_WIN32)
#define popen _popen
#define pclose _pclose
#endif

// the request is in a file, there is no pipe in both directions
static bool sendToCommand(const char *command, const std::string &text, std::string &answer) {
    static std::atomic<int> counter;
    auto path = std::filesystem::temp_directory_path() / ("bb3-settings-" + std::to_string((uint64_t)&counter) + "-" + std::to_string(millis()) + "-" + std::to_string(++counter));
    FILE *file = fopen(path.string().c_str(), "wb");
    if (!file) {
        return false;
    }
    fwrite(text.data(), 1, text.size(), file);
    fclose(file);

    std::string line = std::string(command) + " < \"" + path.string() + "\"";
#if defined(_WIN32)
    // cmd.exe removes the first and the last quotation mark
    line = "\"" + line + "\"";
#endif
    bool result = false;
    FILE *pipe = popen(line.c_str(), "r");
    if (pipe) {
        char buffer[512];
        while (fgets(buffer, sizeof(buffer), pipe)) {
            answer += buffer;
        }
        result = pclose(pipe) == 0;
    }

    std::error_code error;
    std::filesystem::remove(path, error);
    return result;
}

#if defined(EEZ_PLATFORM_CM5_RASPI)
static bool sendToSocket(const std::string &text, std::string &answer) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return false;
    }

    timeval timeout = {};
    timeout.tv_sec = TIMEOUT_S;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

    sockaddr_un address = {};
    address.sun_family = AF_UNIX;
    stringCopy(address.sun_path, sizeof(address.sun_path), SOCKET_PATH);

    bool result = false;
    if (connect(fd, (sockaddr *)&address, sizeof(address)) == 0 && send(fd, text.data(), text.size(), MSG_NOSIGNAL) == (ssize_t)text.size()) {
        shutdown(fd, SHUT_WR);
        char buffer[512];
        ssize_t length;
        while ((length = recv(fd, buffer, sizeof(buffer), 0)) > 0) {
            answer.append(buffer, length);
        }
        result = length == 0;
    }

    close(fd);
    return result;
}
#endif

// the error, "" if it succeeded
static std::string send(const Request &request, Request &values) {
    std::string text;
    for (auto &item : request) {
        // a line of the request ends with the line
        if (item.second.find_first_of("\r\n") != std::string::npos) {
            return "The value is not valid";
        }
        text += item.first + "=" + item.second + "\n";
    }
    text += "\n";

    std::string answer;
    bool sent = false;
    const char *command = getenv("EEZ_BB3_SETTINGS_COMMAND");
    if (command) {
        sent = sendToCommand(command, text, answer);
    } else {
#if defined(EEZ_PLATFORM_CM5_RASPI)
        sent = sendToSocket(text, answer);
#endif
    }
    // it can have a password
    std::fill(text.begin(), text.end(), 0);

    std::string result;
    std::string message;
    size_t pos = 0;
    while (sent && pos < answer.size()) {
        size_t end = answer.find('\n', pos);
        if (end == std::string::npos) {
            end = answer.size();
        }
        std::string line = answer.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        size_t equals = line.find('=');
        if (equals == std::string::npos) {
            continue;
        }
        std::string key = line.substr(0, equals);
        std::string value = line.substr(equals + 1);
        if (key == "result") {
            result = value;
        } else if (key == "message") {
            message = value;
        } else {
            values.push_back({ key, value });
        }
    }

    if (result == "ok") {
        return "";
    }
    return message.empty() ? "The settings service doesn't answer" : message;
}

static uint32_t parseAddress(const std::string &text) {
    uint32_t address;
    return parseIpAddress(text.c_str(), text.size(), address) ? address : 0;
}

static uint32_t prefixToSubnetMask(int prefix) {
    uint32_t mask = prefix >= 1 && prefix <= 32 ? 0xFFFFFFFF << (32 - prefix) : 0;
    return getIpAddress(mask >> 24, (mask >> 16) & 0xFF, (mask >> 8) & 0xFF, mask & 0xFF);
}

static void readStatus() {
    Request values;
    std::string error = send({ { "action", "status" } }, values);

    Status status;
    for (auto &item : values) {
        auto &key = item.first;
        auto &value = item.second;
        if (key == "user") {
            status.user = value;
        } else if (key == "password") {
            status.isPasswordSet = value == "1";
        } else if (key == "ssh") {
            status.isSshInstalled = true;
            status.isSshOn = value == "1";
        } else if (key == "ssh_password") {
            status.isSshPasswordAllowed = value == "1";
        } else if (key == "host_name") {
            status.hostName = value;
        } else if (key == "network_device") {
            status.networkDevice = value;
        } else if (key == "network_method") {
            status.isDhcp = value != "manual";
        } else if (key == "network_address") {
            status.address = parseAddress(value);
        } else if (key == "network_prefix") {
            status.subnetMask = prefixToSubnetMask(atoi(value.c_str()));
        } else if (key == "network_gateway") {
            status.gateway = parseAddress(value);
        } else if (key == "network_dns") {
            status.dns = parseAddress(value);
        } else if (key == "time_zone") {
            status.timeZone = value;
        } else if (key == "ntp") {
            status.isNtpOn = value == "1";
        } else if (key == "ntp_synchronized") {
            status.isNtpSynchronized = value == "1";
        }
    }

    std::lock_guard<std::mutex> lock(g_mutex);
    if (error.empty()) {
        g_status = status;
        g_isStatusKnown = true;
    }
    g_statusTime = millis();
}

#endif // !__EMSCRIPTEN__

////////////////////////////////////////////////////////////////////////////////

void refresh() {
#if !defined(__EMSCRIPTEN__)
    if (!isSupported() || g_isRunning) {
        return;
    }
    bool expected = false;
    if (g_isReadingStatus.compare_exchange_strong(expected, true)) {
        std::thread([] {
            readStatus();
            g_isReadingStatus = false;
        }).detach();
    }
#endif
}

bool getStatus(Status &status) {
    if (!isSupported()) {
        return false;
    }
    bool isKnown;
    bool isOld;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        isKnown = g_isStatusKnown;
        isOld = g_statusTime == 0 || millis() - g_statusTime >= STATUS_PERIOD_MS;
        if (isKnown) {
            status = g_status;
        }
    }
    if (isOld) {
        refresh();
    }
    return isKnown;
}

bool start(const Request &request, FinishedCallback callback) {
#if defined(__EMSCRIPTEN__)
    return false;
#else
    if (!isSupported()) {
        return false;
    }
    bool expected = false;
    if (!g_isRunning.compare_exchange_strong(expected, true)) {
        return false;
    }

    DebugLogInfo(debug_log::LEVEL_BASIC, "settings", "system settings: %s", request[0].second.c_str());

    std::thread([request, callback] {
        Request values;
        std::string error = send(request, values);
        if (!error.empty()) {
            debug_log::report("error", "settings", -1, "%s: %s", request[0].second.c_str(), error.c_str());
        }
        // a status that is read now can be the old one
        while (g_isReadingStatus) {
            sleepMs(10);
        }
        readStatus();
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_callback = callback;
            g_error = error;
            g_values = values;
        }
        gui::sendMessageToGuiThread(gui::GUI_QUEUE_MESSAGE_TYPE_OS_SETTINGS_FINISHED);
    }).detach();

    return true;
#endif
}

void onFinished() {
    FinishedCallback callback;
    std::string error;
    Request values;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        callback = g_callback;
        error = g_error;
        values.swap(g_values);
        g_callback = nullptr;
    }
    g_isRunning = false;
    if (callback) {
        callback(error, values);
    }
}

int subnetMaskToPrefix(uint32_t subnetMask) {
    uint32_t mask =
        ((uint32_t)getIpAddressPartA(subnetMask) << 24) | ((uint32_t)getIpAddressPartB(subnetMask) << 16) |
        ((uint32_t)getIpAddressPartC(subnetMask) << 8) | (uint32_t)getIpAddressPartD(subnetMask);
    for (int prefix = 1; prefix <= 32; prefix++) {
        if (mask == 0xFFFFFFFF << (32 - prefix)) {
            return prefix;
        }
    }
    return -1;
}

} // namespace os_settings
} // namespace eez
