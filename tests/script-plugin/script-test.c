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

// The script language plugin of the tests (tests/system/script_plugin.test.mjs).
// Its scripts, .bb3test files, have one command per line:
//
//   scpi <message>  executes the SCPI message, writes "<error> <response>"
//   sleep <ms>      waits; if the script is stopped meanwhile it writes
//                   "stopped" and ends
//   wait            waits until the script is stopped, writes "stopped"
//   spin            waits (without the host) until stop() of the plugin is
//                   called, writes "stop called"
//   log <text>      writes the text to the debug log of BB3+
//   error <text>    ends the script with the error
//   path            writes the file path of the script
//
// Lines starting with '#' are comments. The output goes to the file
// <script>.out next to the script, one line per command, and "end" when the
// script ends.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "script-plugin.h"

static volatile int g_stopCalled;

static void sleepMs(unsigned ms) {
#ifdef _WIN32
    Sleep(ms);
#else
    usleep(ms * 1000);
#endif
}

static void writeLine(FILE *out, const char *line) {
    fputs(line, out);
    fputc('\n', out);
    fflush(out);
}

static void runCommands(bb3_script_t *script, const bb3_script_host_t *host, FILE *in, FILE *out) {
    const char *path = host->get_file_path(script);

    char line[1024];
    while (fgets(line, sizeof(line), in)) {
        size_t length = strlen(line);
        while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r')) {
            line[--length] = 0;
        }
        if (length == 0 || line[0] == '#') {
            continue;
        }

        char *argument = strchr(line, ' ');
        if (argument) {
            *argument++ = 0;
        } else {
            argument = line + length;
        }

        if (strcmp(line, "scpi") == 0) {
            const char *response;
            size_t responseLength;
            int err = host->scpi(script, argument, &response, &responseLength);
            fprintf(out, "%d %.*s\n", err, (int)responseLength, response);
            fflush(out);
        } else if (strcmp(line, "sleep") == 0) {
            if (host->sleep(script, (uint32_t)atoi(argument))) {
                writeLine(out, "stopped");
                return;
            }
        } else if (strcmp(line, "wait") == 0) {
            while (!host->sleep(script, 10)) {
            }
            writeLine(out, "stopped");
            return;
        } else if (strcmp(line, "spin") == 0) {
            while (!g_stopCalled) {
                sleepMs(5);
            }
            writeLine(out, "stop called");
            return;
        } else if (strcmp(line, "log") == 0) {
            host->log(script, BB3_SCRIPT_LOG_INFO, argument);
        } else if (strcmp(line, "error") == 0) {
            host->error(script, argument);
            return;
        } else if (strcmp(line, "path") == 0) {
            writeLine(out, path);
        } else {
            host->error(script, "unknown command");
            return;
        }
    }
}

static void run(bb3_script_t *script, const bb3_script_host_t *host) {
    g_stopCalled = 0;

    const char *path = host->get_file_path(script);
    FILE *in = fopen(path, "r");
    if (!in) {
        host->error(script, "can't read the script");
        return;
    }

    char outputPath[4096];
    snprintf(outputPath, sizeof(outputPath), "%s.out", path);
    // binary: "\n" line ends on Windows too
    FILE *out = fopen(outputPath, "wb");
    if (!out) {
        fclose(in);
        host->error(script, "can't write the output");
        return;
    }

    runCommands(script, host, in, out);

    writeLine(out, "end");
    fclose(out);
    fclose(in);
}

static void stop(bb3_script_t *script) {
    g_stopCalled = 1;
}

static const char *const EXTENSIONS[] = { ".bb3test", NULL };

static const bb3_script_plugin_t PLUGIN = {
    BB3_SCRIPT_PLUGIN_INTERFACE_VERSION,
    "Test",
    EXTENSIONS,
    run,
    stop,
};

BB3_SCRIPT_PLUGIN_EXPORT const bb3_script_plugin_t *bb3_script_plugin_get(void) {
    return &PLUGIN;
}
