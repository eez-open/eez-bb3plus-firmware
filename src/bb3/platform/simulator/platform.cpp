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

#if defined(EEZ_PLATFORM_SIMULATOR)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <mutex>
#include <string>

#include <eez/core/util.h>

#include <bb3/firmware.h>
#include <bb3/temp_sensor.h>
#include <bb3/io_pins.h>
#include <bb3/uart.h>
#include <bb3/module/module.h>
#include <bb3/module/module-bridge-local.h>
#include <bb3/platform/platform.h>
#include <bb3/platform/ethernet.h>
#include <bb3/push/push_protocol.h>
#include <bb3/platform/simulator/simulator.h>
#include <bb3/platform/simulator/board.h>
#include <bb3/platform/simulator/front_panel.h>

// last: Windows.h defines macros (e.g. interface) that break the other headers
#ifdef _WIN32
#undef INPUT
#undef OUTPUT
#include <Shlobj.h>
#include <Windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace eez {

namespace simulator {

static float g_temperature[temp_sensor::NUM_TEMP_SENSORS];

void setTemperature(int sensor, float value) {
    g_temperature[sensor] = value;
}

float getTemperature(int sensor) {
    return g_temperature[sensor];
}

void exit() {
    eez::shutdown();
}

static std::string g_stateFolder;
static bool g_safeMode;
static uint16_t g_pushPort = push::PUSH_PORT;
static uint16_t g_debuggerPort = DEBUGGER_TCP_PORT;
static bool g_localhostOnly;

static void usage(const char *message, const char *arg) {
    fprintf(stderr, "%s: %s\n", message, arg);
    fprintf(stderr,
        "Options:\n"
        "  --state <folder>        data folder (default ~/.bb3_plus_sim_64bit)\n"
        "  --push-port <port>      push port (default %d)\n"
        "  --debugger-port <port>  flow debugger port (default %d)\n"
        "  --localhost             listen only on 127.0.0.1\n",
        (int)push::PUSH_PORT, (int)DEBUGGER_TCP_PORT);
    fflush(stderr);
    ::exit(2);
}

static uint16_t parsePort(const char *option, const char *value) {
    char *end;
    long port = strtol(value, &end, 10);
    if (*value == 0 || *end != 0 || port < 1 || port > 65535) {
        usage("Invalid port", option);
    }
    return (uint16_t)port;
}

void parseCommandLine(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        bool hasValue = i + 1 < argc;
        if (strcmp(arg, "--state") == 0 && hasValue) {
            g_stateFolder = argv[++i];
            while (g_stateFolder.size() > 1 && (g_stateFolder.back() == '/' || g_stateFolder.back() == '\\')) {
                g_stateFolder.pop_back();
            }
        } else if (strcmp(arg, "--push-port") == 0 && hasValue) {
            g_pushPort = parsePort(arg, argv[++i]);
        } else if (strcmp(arg, "--debugger-port") == 0 && hasValue) {
            g_debuggerPort = parsePort(arg, argv[++i]);
        } else if (strcmp(arg, "--safe-mode") == 0) {
            g_safeMode = true;
        } else if (strcmp(arg, "--localhost") == 0) {
            g_localhostOnly = true;
        } else {
            usage("Unknown option or missing value", arg);
        }
    }
}

} // namespace simulator

namespace platform {

void init() {
    for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; ++i) {
        simulator::g_temperature[i] = 25.0f;
    }

    loadDynamicModuleLibraries();
    gui::initModuleTypeEnum();
}

void tick() {
}

void powerOff() {
}

const char *getBoardRevision() {
    return "";
}

bool isSafeMode() {
    return simulator::g_safeMode;
}

bool getSysmcuVersion(int &, int &) {
    return false;
}

static int g_pins[NUM_IO_PINS];

int readPin(int pin) {
    return g_pins[pin];
}

void writePin(int pin, int state) {
    g_pins[pin] = state;
}

bool isPinAvailable(int pin) {
    return pin >= 0 && pin < NUM_IO_PINS;
}

// the UART: SIMulator:UART receives, SIMulator:UART? returns what was sent
static std::mutex g_uartMutex;
static bool g_uartOpen;
static std::string g_uartTransmitted;
static const size_t UART_TRANSMITTED_MAX_SIZE = 64 * 1024;

bool uartOpen(const UartFormat &format) {
    std::lock_guard<std::mutex> lock(g_uartMutex);
    g_uartOpen = true;
    return true;
}

void uartClose() {
    std::lock_guard<std::mutex> lock(g_uartMutex);
    g_uartOpen = false;
}

bool uartTransmit(const uint8_t *data, size_t size) {
    std::lock_guard<std::mutex> lock(g_uartMutex);
    if (!g_uartOpen || g_uartTransmitted.size() + size > UART_TRANSMITTED_MAX_SIZE) {
        return false;
    }
    g_uartTransmitted.append((const char *)data, size);
    return true;
}

uint16_t getPushPort() {
    return simulator::g_pushPort;
}

uint16_t getDebuggerPort() {
    return simulator::g_debuggerPort;
}

bool isLocalhostOnly() {
    return simulator::g_localhostOnly;
}

// the simulated board (board.h), as r1B4 with the K3C fix
bool hasCouplingRelays() {
    return true;
}

uint8_t getCouplingBoardFlags() {
    return 0;
}

void requestCouplingRelays(uint8_t relays) {
    eez::simulator::board::requestRelays(relays);
}

bool getCouplingRelays(uint8_t &relays) {
    if (eez::simulator::board::isSwitchingRelays()) {
        return false;
    }
    relays = eez::simulator::board::getRelays();
    return true;
}

float readTemperature(int sensor) {
    return simulator::getTemperature(sensor);
}

// a fan with 3000 RPM at 100 %, it stalls below 10 % (a manual level of
// 1 .. 9 % tests the fan failure)
static int g_fanLevel = 10;

void setFanLevel(int level) {
    g_fanLevel = level < 0 ? 0 : level > 100 ? 100 : level;
}

FanState getFanState() {
    FanState state;
    state.installed = true;
    state.stall = g_fanLevel > 0 && g_fanLevel < 10;
    state.level = g_fanLevel;
    state.rpm = g_fanLevel >= 10 ? 30 * g_fanLevel : 0;
    return state;
}

std::string getDataFolderPath() {
    if (!simulator::g_stateFolder.empty()) {
        return simulator::g_stateFolder;
    }
#ifdef _WIN32
    char profilePath[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_PROFILE, NULL, 0, profilePath))) {
        return std::string(profilePath) + (sizeof(void *) == 4 ? "\\.bb3_plus_sim" : "\\.bb3_plus_sim_64bit");
    }
    return sizeof(void *) == 4 ? ".bb3_plus_sim" : ".bb3_plus_sim_64bit";
#elif defined(__EMSCRIPTEN__)
    // kept by the browser (src/emscripten/pre.js)
    return "/data";
#else
    const char *homeDir = getenv("HOME");
    if (!homeDir) {
        struct passwd *pw = getpwuid(getuid());
        homeDir = pw ? pw->pw_dir : "";
    }
    return std::string(homeDir) + (sizeof(void *) == 4 ? "/.bb3_plus_sim" : "/.bb3_plus_sim_64bit");
#endif
}

} // namespace platform

namespace simulator {

void uartReceive(const char *text, size_t textLen) {
    {
        std::lock_guard<std::mutex> lock(platform::g_uartMutex);
        if (!platform::g_uartOpen) {
            return;
        }
    }
    uart::onReceived((const uint8_t *)text, textLen);
}

std::string uartTakeTransmitted() {
    std::lock_guard<std::mutex> lock(platform::g_uartMutex);
    std::string text;
    text.swap(platform::g_uartTransmitted);
    return text;
}

} // namespace simulator
} // namespace eez

#endif
