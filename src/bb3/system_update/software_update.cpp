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
#include <fstream>
#include <mutex>
#include <thread>

#if defined(EEZ_PLATFORM_CM5_RASPI)
#include <unistd.h>
#endif

#include <eez/core/os.h>

#include <bb3/conf_advanced.h>
#include <bb3/datetime.h>
#include <bb3/debug_log.h>
#include <bb3/firmware.h>
#include <bb3/persist_conf.h>
#include <bb3/platform/platform.h>
#include <bb3/gui/app_context.h>

#include <bb3/system_update/software_update.h>

// The version of the Debian package, defined by debian/rules.
#if !defined(BB3_PACKAGE_VERSION)
#define BB3_PACKAGE_VERSION FIRMWARE_VERSION_STRING
#endif

namespace eez {
namespace software_update {

#if defined(EEZ_PLATFORM_CM5_RASPI)
static const char HELPER[] = "/usr/libexec/bb3-plus/update";
static const char DEFAULT_STATUS_FILE[] = "/run/bb3-plus/update";
#endif

static const uint32_t FIRST_CHECK_MS = 60 * 1000;
static const uint32_t CHECK_PERIOD_MS = 24 * 60 * 60 * 1000;
// how long the service has to begin an action
static const uint32_t ACTION_START_TIMEOUT_MS = 15000;
// until then the status can be the one of the action before
static const uint32_t SERVICE_START_MS = 2000;
// the result of an installation is shown if BB3+ starts soon after it
static const uint32_t RESULT_MAX_AGE_S = 60;

static std::mutex g_mutex;
// an action is being started, and the state it will have
static std::atomic<bool> g_isStarting;
static std::atomic<State> g_startingState;
// the status file must be read again
static std::atomic<bool> g_isStatusOld{true};
static std::string g_startError;
// the program file was replaced or removed
static std::atomic<bool> g_isProgramReplaced;
// after a download started by the user: the question to install it
static std::atomic<bool> g_askAfterDownload;

static std::string getCommand(const char *action) {
    const char *command = getenv("EEZ_BB3_UPDATE_COMMAND");
    if (command) {
        std::string text = std::string(command) + " " + action;
#if defined(_WIN32)
        // cmd.exe removes the first and the last quotation mark
        text = "\"" + text + "\"";
#endif
        return text;
    }
#if defined(EEZ_PLATFORM_CM5_RASPI)
    static bool isInstalled = access(HELPER, X_OK) == 0;
    if (isInstalled) {
        return std::string("systemctl start --no-block --no-ask-password bb3-plus-update@") + action + ".service";
    }
#endif
    return "";
}

static std::string getStatusFile() {
    const char *file = getenv("EEZ_BB3_UPDATE_STATUS");
    if (file) {
        return file;
    }
#if defined(EEZ_PLATFORM_CM5_RASPI)
    return DEFAULT_STATUS_FILE;
#else
    return "";
#endif
}

// what the service writes
struct StatusFile {
    std::string state = "idle";
    std::string available;
    std::string previous;
    bool isDownloaded = false;
    uint32_t size = 0;
    int progress = -1;
    std::string message;
    // "installed" or "failed" after an installation
    std::string finished;
    uint32_t time = 0;
    bool hasSource = true;
};

static StatusFile readStatusFile() {
    StatusFile status;
    std::ifstream file(getStatusFile());
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        size_t pos = line.find('=');
        if (pos == std::string::npos) {
            continue;
        }
        std::string key = line.substr(0, pos);
        std::string value = line.substr(pos + 1);
        if (key == "state") {
            status.state = value;
        } else if (key == "available") {
            status.available = value;
        } else if (key == "previous") {
            status.previous = value;
        } else if (key == "downloaded") {
            status.isDownloaded = value == "1";
        } else if (key == "size") {
            status.size = (uint32_t)strtoul(value.c_str(), nullptr, 10);
        } else if (key == "progress") {
            status.progress = atoi(value.c_str());
        } else if (key == "message") {
            status.message = value;
        } else if (key == "finished") {
            status.finished = value;
        } else if (key == "time") {
            status.time = (uint32_t)strtoul(value.c_str(), nullptr, 10);
        } else if (key == "source") {
            status.hasSource = value != "0";
        }
    }
    return status;
}

Status getStatus() {
    Status status;
    status.running = BB3_PACKAGE_VERSION;
    if (getCommand("check").empty()) {
        return status;
    }

    // before the file is read: it is up to date when this has ended
    bool isStarting = g_isStarting;

    // read at most twice a second: the GUI asks in every frame
    static StatusFile file;
    static uint32_t fileTime;
    std::lock_guard<std::mutex> lock(g_mutex);
    uint32_t now = millis();
    if (g_isStatusOld.exchange(false) || now - fileTime >= 500) {
        file = readStatusFile();
        fileTime = now;
    }

    status.available = file.available;
    status.previous = file.previous;
    status.isDownloaded = file.isDownloaded;
    status.size = file.size;
    status.progress = file.progress;
    status.message = file.message;
    status.needsRestart = g_isProgramReplaced;
    status.checkTime = file.time;
    status.hasSource = file.hasSource;

    if (file.state == "checking") {
        status.state = STATE_CHECKING;
    } else if (file.state == "downloading") {
        status.state = STATE_DOWNLOADING;
    } else if (file.state == "installing") {
        status.state = STATE_INSTALLING;
    } else if (file.state == "failed") {
        status.state = STATE_FAILED;
    } else {
        status.state = STATE_IDLE;
    }

    if (isStarting) {
        // the file can still have the state of the action before
        status.state = g_startingState;
        status.message = "";
        status.progress = -1;
    } else if (!g_startError.empty()) {
        status.state = STATE_FAILED;
        status.message = g_startError;
    }

    // the text of SYSTem:UPDate:SOFTware?
    if (status.state == STATE_IDLE && !status.hasSource && status.message.empty()) {
        status.message = "There is no package source of BB3+";
    }

    // the file isn't written when the packages are updated in another way
    if (status.available == status.running) {
        status.available = "";
        status.isDownloaded = false;
    }

    return status;
}

static bool isBusy(const StatusFile &file) {
    return file.state == "checking" || file.state == "downloading" || file.state == "installing";
}

static void setStartError(const std::string &error) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_startError = error;
    }
    if (!error.empty()) {
        debug_log::report("error", "update", -1, "%s", error.c_str());
    }
}

// Starts the action, in its own thread: the command can take a while.
// fileState: the state of the status file when the service has begun.
static bool startAction(const char *action, State state, const char *fileState, void (*onBegun)()) {
    std::string command = getCommand(action);
    if (command.empty()) {
        return false;
    }

    bool expected = false;
    if (!g_isStarting.compare_exchange_strong(expected, true)) {
        return false;
    }
    if (isBusy(readStatusFile())) {
        g_isStarting = false;
        return false;
    }
    g_startingState = state;
    setStartError("");

    DebugLogInfo(debug_log::LEVEL_BASIC, "update", "software update: %s", action);

    std::thread([command, fileState, onBegun] {
        if (std::system(command.c_str()) != 0) {
            setStartError("The update service can't be started");
        } else {
            uint32_t startTime = millis();
            while (true) {
                auto file = readStatusFile();
                if (file.state == fileState) {
                    if (onBegun) {
                        onBegun();
                    }
                    break;
                }
                if ((file.state == "failed" || !onBegun) && millis() - startTime > SERVICE_START_MS) {
                    // the service has already ended, the result is in the file
                    break;
                }
                if (millis() - startTime > ACTION_START_TIMEOUT_MS) {
                    setStartError("The update service doesn't begin");
                    break;
                }
                sleepMs(50);
            }
        }
        g_isStatusOld = true;
        g_isStarting = false;
    }).detach();

    return true;
}

bool check() {
    return startAction("check", STATE_CHECKING, "checking", nullptr);
}

bool download(bool askToInstall) {
    if (!startAction("download", STATE_DOWNLOADING, "downloading", nullptr)) {
        return false;
    }
    g_askAfterDownload = askToInstall;
    return true;
}

// the service has the lock now and waits for the end of BB3+
static void endForInstallation() {
    eez::restart();
}

bool install() {
    return startAction("install", STATE_INSTALLING, "installing", endForInstallation);
}

bool rollback() {
    return startAction("rollback", STATE_INSTALLING, "installing", endForInstallation);
}

static void checkProgramFile() {
#if defined(EEZ_PLATFORM_CM5_RASPI)
    char path[512];
    ssize_t length = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (length > 0) {
        path[length] = 0;
        // "/usr/bin/bb3-plus (deleted)" after the package was updated
        g_isProgramReplaced = strstr(path, " (deleted)") != nullptr;
    }
#endif
}

// The result of the installation that ended just before this start.
static void showResult(const StatusFile &file) {
    static char message[256];
    snprintf(message, sizeof(message), "%s", file.message.c_str());
    if (file.finished == "installed") {
        gui::g_deviceAppContext.infoMessage(message);
    } else {
        gui::g_deviceAppContext.errorMessage(message);
    }
}

void tick() {
    if (getCommand("check").empty()) {
        return;
    }

    static uint32_t startTime = millis();
    static uint32_t lastCheckTime;
    static bool isResultShown;
    static bool isChecked;

    uint32_t now = millis();

    // after the welcome page
    if (!isResultShown && now - startTime > 10000) {
        isResultShown = true;
        auto file = readStatusFile();
        if (!file.finished.empty() && datetime::nowUtc() - file.time < RESULT_MAX_AGE_S) {
            showResult(file);
        }
    }

    checkProgramFile();

    auto status = getStatus();

    if (persist_conf::devConf.updateCheckEnabled && !platform::isSafeMode()) {
        if (isChecked ? now - lastCheckTime >= CHECK_PERIOD_MS : now - startTime >= FIRST_CHECK_MS) {
            isChecked = true;
            lastCheckTime = now;
            check();
        }
    }

    // a new version: once
    if (
        status.state == STATE_IDLE && !status.available.empty() && !platform::isSafeMode() &&
        strcmp(persist_conf::devConf.updateAnnounced, status.available.c_str()) != 0
    ) {
        persist_conf::setUpdateAnnounced(status.available.c_str());
        static char message[128];
        snprintf(message, sizeof(message), "BB3+ %s is available.\nSettings, System info, System update", status.available.c_str());
        gui::g_deviceAppContext.infoMessage(message);
    }

    if (g_askAfterDownload && status.state != STATE_DOWNLOADING && !g_isStarting) {
        g_askAfterDownload = false;
        if (status.state == STATE_IDLE && status.isDownloaded) {
            gui::sendMessageToGuiThread(gui::GUI_QUEUE_MESSAGE_TYPE_ASK_TO_INSTALL_UPDATE);
        }
    }
}

} // namespace software_update
} // namespace eez
