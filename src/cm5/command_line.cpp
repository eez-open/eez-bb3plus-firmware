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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <bb3/conf_advanced.h>

#include "command_line.h"

namespace eez {
namespace platform {

static CommandLine g_commandLine;

const CommandLine &getCommandLine() {
    return g_commandLine;
}

static void printUsage(FILE *file) {
    fprintf(file,
        "Options:\n"
        "  --state <folder>  data folder (default ~/.bb3_plus)\n"
        "  --watchdog        SYSMCU resets the modules when BB3+ stops\n"
        "  --power-off       Shutdown powers off the instrument, Reboot reboots Linux\n"
        "  --safe-mode       don't start the modules\n"
        "  --tell-power-off  tell SYSMCU that Linux is being powered off and exit\n"
        "  --version         print the version and exit\n"
        "  --help            print this text and exit\n");
    fflush(file);
}

void parseCommandLine(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "--state") == 0 && i + 1 < argc && argv[i + 1][0]) {
            std::string &folder = g_commandLine.stateFolder;
            folder = argv[++i];
            while (folder.size() > 1 && folder.back() == '/') {
                folder.pop_back();
            }
        } else if (strcmp(arg, "--watchdog") == 0) {
            g_commandLine.watchdog = true;
        } else if (strcmp(arg, "--power-off") == 0) {
            g_commandLine.powerOff = true;
        } else if (strcmp(arg, "--safe-mode") == 0) {
            g_commandLine.safeMode = true;
        } else if (strcmp(arg, "--tell-power-off") == 0) {
            g_commandLine.tellPowerOff = true;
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

} // namespace platform
} // namespace eez

#endif
