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

#include <stdlib.h>
#include <string.h>

#include <eez/core/util.h>
#include <eez/fs/fs.h>

#include <bb3/firmware.h>
#include <bb3/temp_sensor.h>
#include <bb3/io_pins.h>
#include <bb3/module/module.h>
#include <bb3/module/module-bridge-local.h>
#include <bb3/platform/platform.h>
#include <bb3/platform/simulator/simulator.h>
#include <bb3/platform/simulator/front_panel.h>

// last: Windows.h defines macros (e.g. interface) that break the other headers
#ifdef _WIN32
#undef INPUT
#undef OUTPUT
#include <Shlobj.h>
#include <Windows.h>
#include <direct.h>
#elif !defined(__EMSCRIPTEN__)
#include <pwd.h>
#include <sys/stat.h>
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

static int g_pins[NUM_IO_PINS];

int readPin(int pin) {
    return g_pins[pin];
}

void writePin(int pin, int state) {
    g_pins[pin] = state;
}

} // namespace platform

// The files are in the home directory: .bb3_plus_sim_64bit (.bb3_plus_sim for
// a 32-bit build), in /eez_modular_firmware for Emscripten.
char *getConfFilePath(const char *fileName) {
    static char filePath[1024];

    *filePath = 0;

#ifdef _WIN32
    if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_PROFILE, NULL, 0, filePath))) {
        stringAppendString(filePath, sizeof(filePath), sizeof(void*) == 4 ? "\\.bb3_plus_sim" : "\\.bb3_plus_sim_64bit");
        _mkdir(filePath);
        stringAppendString(filePath, sizeof(filePath), "\\");
    }
#elif defined(__EMSCRIPTEN__)
    stringAppendString(filePath, sizeof(filePath), "/eez_modular_firmware/");
#else
    const char *homeDir = getenv("HOME");
    if (!homeDir) {
        homeDir = getpwuid(getuid())->pw_dir;
    }
    if (homeDir) {
        stringAppendString(filePath, sizeof(filePath), homeDir);
        stringAppendString(filePath, sizeof(filePath), sizeof(void*) == 4 ? "/.bb3_plus_sim" : "/.bb3_plus_sim_64bit");
        mkdir(filePath, S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH);
        stringAppendString(filePath, sizeof(filePath), "/");
    }
#endif

    char *q = filePath + strlen(filePath);
    char *end = filePath + sizeof(filePath) - 1;
    for (const char *p = fileName; *p && q < end; p++) {
#ifdef _WIN32
        *q++ = *p == '/' ? '\\' : *p;
#else
        *q++ = *p == '\\' ? '/' : *p;
#endif
    }
    *q = 0;

    return filePath;
}

} // namespace eez

#endif
