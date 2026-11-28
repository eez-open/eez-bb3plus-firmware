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
// that thread, except is_stopping(), log() and wait_event(), which any thread
// can call.
//
// The GUI of a script: the .res file of a BB3+ Script project (EEZ Studio),
// whose native variables the script serves. gui_open() shows it, gui_set()
// and gui_get() set and read its variables, wait_event() gives what the user
// did: a change of a variable, an action, the GUI closed.
//
// The dialogs of BB3+ (with or without the GUI of the script): a message, a
// yes/no question, a selection, the keypads. The answer of a dialog comes as
// an event, the script waits for it as it likes; no BB3+ thread waits.

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// BB3+ loads only a plugin built for the same version
#define BB3_SCRIPT_PLUGIN_INTERFACE_VERSION 3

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

// A value of a GUI variable.
typedef enum {
    BB3_SCRIPT_VALUE_NONE,
    BB3_SCRIPT_VALUE_BOOLEAN,
    // integer, enum (the value of the member)
    BB3_SCRIPT_VALUE_INTEGER,
    // float, double
    BB3_SCRIPT_VALUE_NUMBER,
    // UTF-8
    BB3_SCRIPT_VALUE_STRING
} bb3_script_value_type_t;

typedef struct {
    bb3_script_value_type_t type;
    int boolean;
    int64_t integer;
    double number;
    const char *string;
} bb3_script_value_t;

typedef enum {
    // the user (or the flow of the GUI) changed a variable: name, value
    BB3_SCRIPT_EVENT_CHANGE,
    // the user ran a native action: name
    BB3_SCRIPT_EVENT_ACTION,
    // the GUI is no longer shown (not after gui_close())
    BB3_SCRIPT_EVENT_CLOSED,
    // the answer of a dialog: request, value (BB3_SCRIPT_VALUE_NONE: canceled)
    BB3_SCRIPT_EVENT_DIALOG_RESULT
} bb3_script_event_type_t;

typedef struct {
    bb3_script_event_type_t type;
    const char *name;
    bb3_script_value_t value;
    // BB3_SCRIPT_EVENT_DIALOG_RESULT: the request of the dialog function
    uint32_t request;
} bb3_script_event_t;

typedef enum {
    BB3_SCRIPT_MESSAGE_INFO,
    BB3_SCRIPT_MESSAGE_ERROR
} bb3_script_message_type_t;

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

    // The GUI functions return 0 or a BB3+ SCPI error number: 774 not the GUI
    // of a BB3+ Script project, 775 no GUI open, 776 unknown variable or
    // page, 777 a dialog of the script is open, -104 a value of the wrong
    // type, -224 a value that isn't one of the enum (or of the dialog), -256
    // file not found.

    // Loads the GUI (a .res file, a path in the file system of the OS) and
    // shows its first page; a GUI that is open is closed first.
    int (*gui_open)(bb3_script_t *script, const char *res_path);

    // Sets a variable of the GUI. A number is converted to the type of the
    // variable; an enum takes the value or the name of a member.
    int (*gui_set)(bb3_script_t *script, const char *name, const bb3_script_value_t *value);

    // The value of a variable of the GUI; a string is valid until the next
    // call.
    int (*gui_get)(bb3_script_t *script, const char *name, bb3_script_value_t *value);

    // Shows another page of the GUI.
    int (*gui_show_page)(bb3_script_t *script, const char *page_name);

    // Closes the GUI.
    void (*gui_close)(bb3_script_t *script);

    // Waits up to timeout_ms for an event of the GUI. Returns 1 with *event
    // (its strings valid until the next call), 0 if none came. One thread at
    // a time.
    int (*wait_event)(bb3_script_t *script, bb3_script_event_t *event, uint32_t timeout_ms);

    // A message in a toast (no answer).
    void (*gui_message)(bb3_script_t *script, bb3_script_message_type_t type, const char *text);

    // The dialogs: one of a script at a time. The answer is the event
    // BB3_SCRIPT_EVENT_DIALOG_RESULT with the request (any number the plugin
    // chooses); its value is BB3_SCRIPT_VALUE_NONE when the user canceled
    // or the dialog was closed otherwise. The open dialog closes when the
    // script ends.

    // Yes or no: BOOLEAN.
    int (*gui_confirm)(bb3_script_t *script, uint32_t request, const char *text);

    // One of the options: INTEGER, its index.
    int (*gui_select)(bb3_script_t *script, uint32_t request, const char *const *options, uint32_t count, int32_t default_index);

    // The numeric keypad: NUMBER. unit: the name of a BB3+ unit ("V", "mA",
    // "Hz", ...), NULL or "" for none.
    int (*gui_input_number)(bb3_script_t *script, uint32_t request, const char *label, const char *unit, double min, double max, double value);

    // The numeric keypad for an integer: INTEGER.
    int (*gui_input_integer)(bb3_script_t *script, uint32_t request, const char *label, int64_t min, int64_t max, int64_t value);

    // The text keypad: STRING.
    int (*gui_input_text)(bb3_script_t *script, uint32_t request, const char *label, uint32_t min_chars, uint32_t max_chars, const char *value);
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

    // The script is to stop (SCRipt:STOP, Stop on the Scripts page, the
    // shutdown):
    // run() must return soon. Called from another thread while run() runs.
    // NULL if the plugin only checks is_stopping() and the result of sleep().
    void (*stop)(bb3_script_t *script);
} bb3_script_plugin_t;

typedef const bb3_script_plugin_t *(*bb3_script_plugin_get_func_t)(void);

#ifdef __cplusplus
}
#endif
