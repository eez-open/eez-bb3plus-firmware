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

// The interface between BB3+ and a script language plugin. A plugin is a
// dynamic library, script-<language>.dll (.so, .dylib), that runs the scripts
// of one language. BB3+ loads the plugins it finds next to its executable (on
// the CM5 also in /usr/lib/bb3-plus/scripting, EEZ_BB3_SCRIPT_PLUGIN_PATH
// replaces these folders) and starts a script with the plugin of the script's
// file extension.
//
// BB3+ runs each script in its own thread and calls run() there. run()
// returns when the script has ended. The functions of the host are called from
// that thread, except is_stopping() and log(), which any thread can call.

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// BB3+ loads only a plugin built for the same version
#define BB3_SCRIPT_PLUGIN_INTERFACE_VERSION 1

// the function the plugin exports, see bb3_script_plugin_get_func_t
#define BB3_SCRIPT_PLUGIN_GET_FUNC_NAME "bb3_script_plugin_get"

#if defined(_WIN32)
#define BB3_SCRIPT_PLUGIN_EXPORT __declspec(dllexport)
#else
#define BB3_SCRIPT_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

// One running script. BB3+ gives it to run() and stop(), the plugin gives it
// back to the functions of the host.
typedef struct bb3_script bb3_script_t;

typedef enum {
    BB3_SCRIPT_LOG_INFO,
    BB3_SCRIPT_LOG_WARNING,
    BB3_SCRIPT_LOG_ERROR
} bb3_script_log_severity_t;

// What BB3+ gives the plugin.
typedef struct {
    // The path of the script file in the file system of the OS (not the BB3+
    // path of SCRipt:RUN).
    const char *(*get_file_path)(bb3_script_t *script);

    // Executes one SCPI program message (a command, a query or several of
    // them separated by ';') with the script's own SCPI context. *response:
    // the output without the line end, empty for a command, valid until the
    // next call. Returns 0, or the number of the first SCPI error of the
    // message. All the errors also go to the error queue of the context
    // (SYSTem:ERRor?), as in any SCPI context.
    int (*scpi)(bb3_script_t *script, const char *message, const char **response, size_t *response_length);

    // Waits ms milliseconds. Returns 1 early when the script is to stop,
    // otherwise 0.
    int (*sleep)(bb3_script_t *script, uint32_t ms);

    // 1 after the script was asked to stop. Any thread can call it.
    int (*is_stopping)(bb3_script_t *script);

    // A message in the debug log of BB3+ (category "script"). Any thread can
    // call it.
    void (*log)(bb3_script_t *script, bb3_script_log_severity_t severity, const char *message);

    // The script ended with an error (an uncaught exception, a crash of the
    // interpreter): BB3+ writes it to the debug log and shows it in an error
    // toast. Only the first call of a run is reported.
    void (*error)(bb3_script_t *script, const char *message);
} bb3_script_host_t;

// What the plugin gives BB3+.
typedef struct {
    uint32_t interface_version; // BB3_SCRIPT_PLUGIN_INTERFACE_VERSION

    // the name of the language, e.g. "Python"
    const char *language;

    // the file extensions of the scripts, with the dot, NULL at the end, e.g.
    // { ".py", NULL }
    const char *const *extensions;

    // Runs the script and returns when it has ended.
    void (*run)(bb3_script_t *script, const bb3_script_host_t *host);

    // The script is to stop (SCRipt:STOP, the file manager, the shutdown):
    // run() must return soon. Called from another thread while run() runs.
    // NULL if the plugin only checks is_stopping() and the result of sleep().
    void (*stop)(bb3_script_t *script);
} bb3_script_plugin_t;

typedef const bb3_script_plugin_t *(*bb3_script_plugin_get_func_t)(void);

#ifdef __cplusplus
}
#endif
