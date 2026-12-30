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

// Debug log, independent of the event queue (Logs folder): the records are
// written, by the debug log thread, to the files in the Debug folder.
//
// Every place that logs checks the level first, with DebugLogEnabled, and
// does nothing else if the level is lower, e.g.:
//
//     if (DebugLogEnabled(debug_log::LEVEL_SCPI)) {
//         debug_log::Record record(debug_log::LEVEL_SCPI, "scpi");
//         ...
//         record.write();
//     }
//
// or, for a text message, with the DebugLog macros, which check the level
// before the arguments are evaluated:
//
//     DebugLogError(debug_log::LEVEL_BASIC, "mqtt", "connect error: %d", (int)status);
//
// The BB3+ code uses only this interface, not DebugTrace, InfoTrace and
// ErrorTrace of eez-framework (eez/core/debug.h). The eez-framework traces
// are not in the debug log. The records logged before debug_log::init (the
// configuration file and platform::init at the boot) are written when the
// debug log starts, or dropped if its level is off. The errors and warnings
// of debug_log::report (the platform, the module links) and of the modules
// (modules::reportModuleError, ModuleComm::reportError) are also written to
// stderr. Nothing is logged to stdout: it is the serial SCPI console
// (console.h).
//
// File format (JSON Lines): one JSON object per line, the first keys are
// always the same:
//
//     {"time":"2026-10-21 12:34:56.789","us":12345678,"level":2,"cat":"scpi",...}
//
//     time   local time of the record
//     us     microseconds since the firmware was started, for the precise
//            time differences (records logged at the same time from
//            different threads can be a few microseconds out of order)
//     level  verbosity level of the record (LEVEL_...), the record is in the
//            file only if the debug log level was at least this level
//     cat    category, see below
//
// optionally followed by:
//
//     sev    severity "info", "warning" or "error" (debug if not present)
//     slot   slot number (1 - NUM_SLOTS) of the module
//     msg    text message
//
// and the keys specific to the category (see the places that write them):
//
//     log     the debug log itself, the first line of each file has
//             "firmware", "debugLevel" (the level when the file was started)
//             and "part" (1, 2, ... for the files of the same session)
//     system, ethernet, mqtt, datetime, profile, uart, usb, gui, flow, ...
//             messages (DebugLog macros) of the firmware parts
//     platform  messages of the CM5 drivers (SYSMCU, I2C, IO expander,
//             touch, IO port and its UART)
//     update  the system update (system_update.h): the steps, the
//             bootloader of the module, the result
//     script  messages of the scripting (apps)
//     event   event queue event: "id"
//     scpi    command line executed in a SCPI context: "src" ("serial",
//             "ethernet1" .. "ethernet4" (SCPI port connections), "uart",
//             "push1" .. "push4" (push port connections), "flow" (the SCPI
//             component of a flow, "slot" if it is the flow of a module) or
//             "script" (a script of a script plugin)), "cmd", "out" (output
//             of the queries), "errors" (array of the SCPI error numbers),
//             "durationUs"; "cmdLength" and "outLength" are added if "cmd"
//             or "out" is truncated
//     push    push port connections
//     module  module, "type":
//               "boot"      module boot result
//               "comm"      communication errors, resync, assets request
//               "metadata"  assets metadata, a record per line of text
//               "scpi"      SCPI command forwarded to the module: "cmd"
//                           (pattern), "result", "durationUs", ...
//               "scpi-client"  query of BB3+ to the module: "cmd", "ch",
//                           "err" (SCPI error, 0 if none), "durationUs"
//               "flow"      error in the flow of the module: "msg"
//               "record"    record of a frame sent ("dir":"tx") or received
//                           ("rx"): "tag", "name", "ch", "len", "value" or
//                           "data"; a received record only when its value
//                           changes,
//                           FIELD_SAMPLES and POWER_STATE (in every frame)
//                           are only in the frames
//               "frame"     used part of the frame sent or received: "dir",
//                           "len", "data"; empty frames are not logged
//
// Binary data is a hex string. Session (one run of the firmware) is in the
// files Debug/debug_YYYYMMDD_HHMMSS.jsonl, with _2, _3, ... before the
// extension for the next parts when the file grows larger than
// MAX_FILE_SIZE. All these files together are at most about MAX_TOTAL_SIZE:
// when a new one is started the oldest are deleted, also the first parts of the
// same session. A file with another name (renamed, copied) isn't counted and is
// never deleted. While the disk has less than MIN_FREE_SPACE free nothing is
// written, the records are dropped and counted (a "log" record with their
// number follows).
//
// The records can also be sent to the connections of the push port
// (bb3/push/push.h, SUBScribe:LOG), each with its own level. The level of
// the file (DEBUg:LOG:LEVel) and the levels of the subscriptions are
// independent: a record goes to the file if its level is up to the level of
// the file, and to a subscriber if it is up to the level of the subscription.

#pragma once

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include <atomic>
#include <string>

// printf format check of the arguments
#if defined(__GNUC__)
#define DEBUG_LOG_PRINTF_FORMAT(formatIndex, firstArgIndex) __attribute__((format(printf, formatIndex, firstArgIndex)))
#else
#define DEBUG_LOG_PRINTF_FORMAT(formatIndex, firstArgIndex)
#endif

namespace eez {
namespace debug_log {

// Each level logs also everything of the lower levels.
enum Level {
    LEVEL_OFF = 0,
    // basic debugging: firmware messages, event queue events, module boot
    // and errors
    LEVEL_BASIC = 1,
    // every SCPI command and its result
    LEVEL_SCPI = 2,
    // Module communication, without the frames: fields sent and
    // received, SCPI commands forwarded to the modules, assets metadata as
    // text
    LEVEL_MODULE = 3,
    // Module communication frames
    LEVEL_MODULE_FRAMES = 4,

    LEVEL_MAX = LEVEL_MODULE_FRAMES
};

// the higher of the level of the file and the level of the subscriptions,
// a record of a higher level is not logged at all (DebugLogEnabled)
extern std::atomic<int> g_level;

// Called after the persistent configuration is loaded, sets the level saved
// in it.
void init();

// Writes all the records logged so far, called at shutdown.
void flush();

// level of the file
int getLevel();
// Sets and saves the level of the file.
void setLevel(int level);

// Gets the line (without the line terminator) of every record with a level up
// to the subscription level, in the thread that logs the record.
typedef void (*RecordSubscriber)(int level, const char *line, size_t length);

// Sets the subscriber and the highest level of the subscriptions (LEVEL_OFF:
// no subscription), see bb3/push/push.h.
void setSubscription(int level, RecordSubscriber subscriber);

// Microseconds since the firmware was started ("us" of the records).
uint64_t getTimeUs();

class Record {
public:
    Record(int level, const char *category);

    Record &slot(int slotIndex);
    Record &severity(const char *severity);

    Record &str(const char *key, const char *value);
    Record &str(const char *key, const char *value, size_t length);
    Record &num(const char *key, int64_t value);
    Record &real(const char *key, double value);
    Record &boolean(const char *key, bool value);
    Record &hex(const char *key, const void *data, size_t length);

    // value is already in JSON, e.g. an array
    Record &json(const char *key, const char *value);

    Record &msg(const char *format, ...) DEBUG_LOG_PRINTF_FORMAT(2, 3);
    Record &vmsg(const char *format, va_list args);

    // Adds the record to the log, the record can't be used after it.
    void write();

    // The record as a line of the file, instead of write().
    std::string finish();

private:
    int m_level;
    std::string m_line;

    void key(const char *key);
};

// Writes a record with msg, severity is nullptr for debug and slotIndex -1
// if the record is not for a slot.
void message(int level, const char *category, const char *severity, int slotIndex, const char *format, ...) DEBUG_LOG_PRINTF_FORMAT(5, 6);

// An error or a warning ("error" or "warning") of the platform, a module link
// or the configuration: a record at LEVEL_BASIC and the message on stderr, so
// it is seen also while the debug log is off (its default). slotIndex is -1
// if it is not for a slot.
void report(const char *severity, const char *category, int slotIndex, const char *format, ...) DEBUG_LOG_PRINTF_FORMAT(4, 5);

} // namespace debug_log
} // namespace eez

// The only check before the debug logging code.
#define DebugLogEnabled(level) (::eez::debug_log::g_level.load(std::memory_order_relaxed) >= (level))

// Text message (printf format, without the line terminator) in the category,
// the arguments are evaluated only if the level is enabled.
#define DebugLog(level, category, ...) \
    (DebugLogEnabled(level) ? ::eez::debug_log::message(level, category, nullptr, -1, __VA_ARGS__) : (void)0)
#define DebugLogInfo(level, category, ...) \
    (DebugLogEnabled(level) ? ::eez::debug_log::message(level, category, "info", -1, __VA_ARGS__) : (void)0)
#define DebugLogWarning(level, category, ...) \
    (DebugLogEnabled(level) ? ::eez::debug_log::message(level, category, "warning", -1, __VA_ARGS__) : (void)0)
#define DebugLogError(level, category, ...) \
    (DebugLogEnabled(level) ? ::eez::debug_log::message(level, category, "error", -1, __VA_ARGS__) : (void)0)
