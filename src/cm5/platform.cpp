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

#if defined(EEZ_PLATFORM_CM5_RASPI)

#include <math.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#include <eez/core/util.h>

#include <bb3/conf_advanced.h>
#include <bb3/platform/platform.h>
#include <bb3/platform/ethernet.h>
#include <bb3/push/push_protocol.h>

#include "command_line.h"
#include "io_port.h"
#include "ioexp.h"
#include "sysmcu_spi.h"
#include "sysmcu_protocol.h"
#include <bb3/coupling/coupling_relays.h>
#include <bb3/sysmcu.h>
#include <bb3/system.h>
#include <bb3/temp_sensor.h>
#include "touch.h"

namespace eez {
namespace platform {

void init() {
    sysmcu_init();
    ioexp_init();
    touch_init();
    io_port_init();
}

void tick() {
    sysmcu_tick();
    ioexp_tick();
}

static std::string g_stateFolder;

static void printUsage(FILE *file) {
    fprintf(file,
        "Options:\n"
        "  --state <folder>  data folder (default ~/.bb3_plus)\n"
        "  --version         print the version and exit\n"
        "  --help            print this text and exit\n");
    fflush(file);
}

void parseCommandLine(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "--state") == 0 && i + 1 < argc && argv[i + 1][0]) {
            g_stateFolder = argv[++i];
            while (g_stateFolder.size() > 1 && g_stateFolder.back() == '/') {
                g_stateFolder.pop_back();
            }
        } else if (strcmp(arg, "--version") == 0) {
            printf("%s\n", FIRMWARE_VERSION_STRING);
            fflush(stdout);
            ::exit(0);
        } else if (strcmp(arg, "--help") == 0) {
            printUsage(stdout);
            ::exit(0);
        } else {
            fprintf(stderr, "Unknown option or missing value: %s\n", arg);
            printUsage(stderr);
            ::exit(2);
        }
    }
}

std::string getDataFolderPath() {
    if (!g_stateFolder.empty()) {
        return g_stateFolder;
    }
    const char *homeDir = getenv("HOME");
    if (!homeDir) {
        struct passwd *pw = getpwuid(getuid());
        homeDir = pw ? pw->pw_dir : "";
    }
    return std::string(homeDir) + "/.bb3_plus";
}

uint16_t getPushPort() {
    return push::PUSH_PORT;
}

uint16_t getDebuggerPort() {
    return DEBUGGER_TCP_PORT;
}

bool isLocalhostOnly() {
    return false;
}

// SYSMCU switches the relays (sysmcu.cpp sends the request in every frame)
bool hasCouplingRelays() {
    return (g_sysmcuCouplingStatus & SYSMCU_COUPLING_STATUS_SUPPORTED) != 0;
}

uint8_t getCouplingBoardFlags() {
    return (g_sysmcuCouplingStatus & SYSMCU_COUPLING_STATUS_K3C_SWAPPED) != 0 ? COUPLING_BOARD_K3C_SWAPPED : 0;
}

void requestCouplingRelays(uint8_t relays) {
    g_sysmcuCouplingRequest = relays;
}

bool getCouplingRelays(uint8_t &relays) {
    if ((g_sysmcuCouplingStatus & SYSMCU_COUPLING_STATUS_BUSY) != 0 || g_sysmcuCouplingRelays != g_sysmcuCouplingRequest) {
        return false;
    }
    relays = (uint8_t)g_sysmcuCouplingRelays;
    return true;
}

// The state from SYSMCU is valid while its frames come when the link is
// serviced: not older than SYSMCU_STATE_TIMEOUT_MS at the last sysmcu_tick.
// Measured from the last tick, not from now, because the boot test reads it
// before the control thread exchanges frames (only the first frame of
// sysmcu_init has come then).
static const uint64_t SYSMCU_STATE_TIMEOUT_MS = 2000;

static bool isSysmcuStateValid() {
    return g_sysmcuLastFrameMs != 0 && g_sysmcuLastTickMs - g_sysmcuLastFrameMs < SYSMCU_STATE_TIMEOUT_MS;
}

static float readCpuTemperature() {
    FILE *fp = fopen("/sys/class/thermal/thermal_zone0/temp", "r");
    if (!fp) {
        return NAN;
    }
    long milliCelsius;
    bool ok = fscanf(fp, "%ld", &milliCelsius) == 1;
    fclose(fp);
    return ok ? milliCelsius / 1000.0f : NAN;
}

float readTemperature(int sensor) {
    if (sensor == temp_sensor::CM5) {
        return readCpuTemperature();
    }
    if (sensor == temp_sensor::SYSMCU) {
        if (!isSysmcuStateValid() || (g_sysmcuStatus & SYSMCU_STATUS_TEMPERATURE_VALID) == 0) {
            return NAN;
        }
        return g_sysmcuTemperature / 100.0f;
    }
    return NAN;
}

void setFanLevel(int level) {
    g_sysmcuFanRequest = level < 0 ? 0 : level > 100 ? 100 : level;
}

FanState getFanState() {
    FanState state = {};
    if (isSysmcuStateValid() && (g_sysmcuStatus & SYSMCU_STATUS_FAN_CONTROLLER) != 0) {
        state.installed = true;
        state.stall = (g_sysmcuStatus & SYSMCU_STATUS_FAN_STALL) != 0;
        state.level = (int)g_sysmcuFanLevel;
        state.rpm = (int)g_sysmcuFanRpm;
    }
    return state;
}

} // namespace platform
} // namespace eez

#endif
