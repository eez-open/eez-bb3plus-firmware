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
#include <time.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <system_error>
#include <thread>
#include <tuple>
#include <vector>

#include <bb3/storage/file.h>

#include <bb3/debug_log.h>
#include <bb3/firmware.h>
#include <bb3/persist_conf.h>
#include <bb3/storage/storage.h>

namespace eez {
namespace debug_log {

// records waiting to be written, if there are more they are dropped (and
// counted, see writePending)
static const size_t MAX_PENDING_SIZE = 16 * 1024 * 1024;

// the debug log thread writes the records every WRITE_PERIOD, or earlier
// if there are WRITE_THRESHOLD bytes of them
static const auto WRITE_PERIOD = std::chrono::milliseconds(200);
static const size_t WRITE_THRESHOLD = 256 * 1024;

// MAX_FILE_SIZE: the next part of the session is started in a new file after
// this size
// MAX_TOTAL_SIZE: of all the files of the debug log, the oldest are deleted
// when a new one is started
#if defined(__EMSCRIPTEN__)
// the web simulator keeps its files in the memory of the page
static const size_t MAX_FILE_SIZE = 4 * 1024 * 1024;
static const uint64_t MAX_TOTAL_SIZE = 16 * 1024 * 1024;
#else
static const size_t MAX_FILE_SIZE = 64 * 1024 * 1024;
static const uint64_t MAX_TOTAL_SIZE = 1024 * 1024 * 1024;
#endif

// Without this much free space on the disk nothing is written. More than the
// MIN_FREE_SPACE of the history (history_internal.h): the debug log stops
// before the recordings do.
static const uint64_t MIN_FREE_SPACE = 512 * 1024 * 1024;

std::atomic<int> g_level(LEVEL_BASIC);

// the records logged before init are kept at LEVEL_BASIC, init sets the
// saved level
static std::atomic<int> g_fileLevel(LEVEL_BASIC);
static std::atomic<int> g_subscriptionLevel(LEVEL_OFF);
static std::atomic<RecordSubscriber> g_subscriber(nullptr);
// g_level is updated from the file and subscription levels under this mutex
static std::mutex g_levelMutex;

static const auto g_startTime = std::chrono::steady_clock::now();

struct State {
    std::mutex mutex;
    std::condition_variable writeRequested;
    std::string pending;
    uint32_t numDropped = 0;

    // file is used by the debug log thread and flush
    std::mutex fileMutex;
    storage::File file;
    // debug_YYYYMMDD_HHMMSS, set when the first file of the session is
    // created
    char sessionName[32] = {};
    int part = 0;
    size_t fileSize = 0;
    bool fileErrorReported = false;
    bool diskFullReported = false;
};

// Created before main, so the records can be logged also before init (they
// are written when the debug log thread is started). Never deleted: the
// debug log thread is detached and runs until the process exits, also while
// the static objects are destroyed.
static State *g_state = new State();

static void threadMain();
static void setFileLevel(int level);

////////////////////////////////////////////////////////////////////////////////

void init() {
    int level = persist_conf::devConf.debugLogLevel;
    if (level < LEVEL_OFF || level > LEVEL_MAX) {
        level = LEVEL_OFF;
    }

    // the records logged before init (at LEVEL_BASIC, the level until now)
    if (level == LEVEL_OFF) {
        std::lock_guard<std::mutex> lock(g_state->mutex);
        g_state->pending.clear();
        g_state->numDropped = 0;
    }

    setFileLevel(level);

    std::thread(threadMain).detach();
}

static void updateLevel() {
    std::lock_guard<std::mutex> lock(g_levelMutex);
    g_level.store(std::max(g_fileLevel.load(), g_subscriptionLevel.load()));
}

static void setFileLevel(int level) {
    g_fileLevel.store(level);
    updateLevel();
}

int getLevel() {
    return g_fileLevel.load();
}

void setLevel(int level) {
    int oldLevel = g_fileLevel.load();
    if (level != oldLevel) {
        // logged with the higher of the two levels
        if (oldLevel > level) {
            message(LEVEL_BASIC, "log", nullptr, -1, "Debug log level changed from %d to %d", oldLevel, level);
            setFileLevel(level);
        } else {
            setFileLevel(level);
            message(LEVEL_BASIC, "log", nullptr, -1, "Debug log level changed from %d to %d", oldLevel, level);
        }
    }
    persist_conf::setDebugLogLevel((uint8_t)level);
}

void setSubscription(int level, RecordSubscriber subscriber) {
    g_subscriber.store(subscriber);
    g_subscriptionLevel.store(level);
    updateLevel();
}

uint64_t getTimeUs() {
    return (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - g_startTime).count();
}

////////////////////////////////////////////////////////////////////////////////

static void appendUInt(std::string &line, uint64_t value) {
    char text[24];
    snprintf(text, sizeof(text), "%llu", (unsigned long long)value);
    line += text;
}

static void appendInt(std::string &line, int64_t value) {
    char text[24];
    snprintf(text, sizeof(text), "%lld", (long long)value);
    line += text;
}

// "YYYY-MM-DD HH:MM:SS.mmm", local time
static void appendTime(std::string &line) {
    auto now = std::chrono::system_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
    time_t seconds = (time_t)(ms / 1000);

    // date and time are formatted once per second in each thread
    thread_local time_t cachedSeconds = (time_t)-1;
    thread_local char cachedText[24];
    if (seconds != cachedSeconds) {
        struct tm tm;
#if defined(_WIN32)
        localtime_s(&tm, &seconds);
#else
        localtime_r(&seconds, &tm);
#endif
        strftime(cachedText, sizeof(cachedText), "%Y-%m-%d %H:%M:%S", &tm);
        cachedSeconds = seconds;
    }

    char text[32];
    snprintf(text, sizeof(text), "%s.%03d", cachedText, (int)(ms % 1000));
    line += text;
}

// Length of the valid UTF-8 sequence of 2 to 4 bytes at p, 0 if there is
// none.
static size_t getUtf8SequenceLength(const uint8_t *p, const uint8_t *end) {
    size_t n;
    uint8_t min = 0x80;
    uint8_t max = 0xBF;
    if (p[0] >= 0xC2 && p[0] <= 0xDF) {
        n = 2;
    } else if (p[0] >= 0xE0 && p[0] <= 0xEF) {
        n = 3;
        if (p[0] == 0xE0) {
            min = 0xA0; // overlong
        } else if (p[0] == 0xED) {
            max = 0x9F; // surrogates
        }
    } else if (p[0] >= 0xF0 && p[0] <= 0xF4) {
        n = 4;
        if (p[0] == 0xF0) {
            min = 0x90; // overlong
        } else if (p[0] == 0xF4) {
            max = 0x8F; // above U+10FFFF
        }
    } else {
        return 0;
    }

    if ((size_t)(end - p) < n || p[1] < min || p[1] > max) {
        return 0;
    }
    for (size_t i = 2; i < n; i++) {
        if ((p[i] & 0xC0) != 0x80) {
            return 0;
        }
    }
    return n;
}

// JSON string, without the quotes. Valid UTF-8 is kept, any other byte is
// escaped as \u00XX.
static void appendEscaped(std::string &line, const char *text, size_t length) {
    static const char HEX_DIGITS[] = "0123456789abcdef";

    const uint8_t *p = (const uint8_t *)text;
    const uint8_t *end = p + length;
    while (p < end) {
        uint8_t ch = *p;
        if (ch == '"' || ch == '\\') {
            line += '\\';
            line += (char)ch;
        } else if (ch == '\n') {
            line += "\\n";
        } else if (ch == '\r') {
            line += "\\r";
        } else if (ch == '\t') {
            line += "\\t";
        } else if (ch >= 0x20 && ch < 0x7F) {
            line += (char)ch;
        } else {
            size_t n = ch >= 0x80 ? getUtf8SequenceLength(p, end) : 0;
            if (n > 0) {
                line.append((const char *)p, n);
                p += n;
                continue;
            }
            line += "\\u00";
            line += HEX_DIGITS[ch >> 4];
            line += HEX_DIGITS[ch & 0x0F];
        }
        p++;
    }
}

static void commit(const std::string &line) {
    std::lock_guard<std::mutex> lock(g_state->mutex);
    if (g_state->pending.size() + line.size() > MAX_PENDING_SIZE) {
        g_state->numDropped++;
        return;
    }
    g_state->pending += line;
    if (g_state->pending.size() >= WRITE_THRESHOLD) {
        g_state->writeRequested.notify_one();
    }
}

////////////////////////////////////////////////////////////////////////////////

Record::Record(int level, const char *category) : m_level(level) {
    m_line.reserve(160);
    m_line += "{\"time\":\"";
    appendTime(m_line);
    m_line += "\",\"us\":";
    appendUInt(m_line, getTimeUs());
    m_line += ",\"level\":";
    appendInt(m_line, level);
    m_line += ",\"cat\":\"";
    m_line += category;
    m_line += '"';
}

void Record::key(const char *key) {
    m_line += ",\"";
    m_line += key;
    m_line += "\":";
}

Record &Record::slot(int slotIndex) {
    if (slotIndex >= 0) {
        return num("slot", slotIndex + 1);
    }
    return *this;
}

Record &Record::severity(const char *severity) {
    if (severity) {
        return str("sev", severity);
    }
    return *this;
}

Record &Record::str(const char *key, const char *value) {
    return str(key, value, value ? strlen(value) : 0);
}

Record &Record::str(const char *key, const char *value, size_t length) {
    this->key(key);
    m_line += '"';
    appendEscaped(m_line, value, length);
    m_line += '"';
    return *this;
}

Record &Record::num(const char *key, int64_t value) {
    this->key(key);
    appendInt(m_line, value);
    return *this;
}

Record &Record::real(const char *key, double value) {
    this->key(key);
    if (value != value) {
        m_line += "\"NaN\"";
    } else if (value > 1.7976931348623157e308) {
        m_line += "\"Infinity\"";
    } else if (value < -1.7976931348623157e308) {
        m_line += "\"-Infinity\"";
    } else {
        char text[32];
        snprintf(text, sizeof(text), "%.9g", value);
        m_line += text;
    }
    return *this;
}

Record &Record::boolean(const char *key, bool value) {
    this->key(key);
    m_line += value ? "true" : "false";
    return *this;
}

Record &Record::hex(const char *key, const void *data, size_t length) {
    static const char HEX_DIGITS[] = "0123456789abcdef";

    this->key(key);
    m_line += '"';
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < length; i++) {
        m_line += HEX_DIGITS[p[i] >> 4];
        m_line += HEX_DIGITS[p[i] & 0x0F];
    }
    m_line += '"';
    return *this;
}

Record &Record::json(const char *key, const char *value) {
    this->key(key);
    m_line += value;
    return *this;
}

Record &Record::msg(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vmsg(format, args);
    va_end(args);
    return *this;
}

Record &Record::vmsg(const char *format, va_list args) {
    va_list argsCopy;
    va_copy(argsCopy, args);

    char text[256];
    int length = vsnprintf(text, sizeof(text), format, args);
    if (length < 0) {
        length = 0;
        text[0] = 0;
    }

    if ((size_t)length < sizeof(text)) {
        str("msg", text, length);
    } else {
        std::vector<char> longText(length + 1);
        vsnprintf(longText.data(), longText.size(), format, argsCopy);
        str("msg", longText.data(), length);
    }

    va_end(argsCopy);
    return *this;
}

std::string Record::finish() {
    m_line += "}\n";
    return std::move(m_line);
}

void Record::write() {
    std::string line = finish();

    if (m_level <= g_subscriptionLevel.load(std::memory_order_relaxed)) {
        RecordSubscriber subscriber = g_subscriber.load();
        if (subscriber) {
            subscriber(m_level, line.data(), line.size() - 1);
        }
    }

    if (m_level <= g_fileLevel.load(std::memory_order_relaxed)) {
        commit(line);
    }
}

////////////////////////////////////////////////////////////////////////////////

void message(int level, const char *category, const char *severity, int slotIndex, const char *format, ...) {
    Record record(level, category);
    record.severity(severity);
    record.slot(slotIndex);
    va_list args;
    va_start(args, format);
    record.vmsg(format, args);
    va_end(args);
    record.write();
}

void report(const char *severity, const char *category, int slotIndex, const char *format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);

    fprintf(stderr, "%s\n", text);

    if (DebugLogEnabled(LEVEL_BASIC)) {
        message(LEVEL_BASIC, category, severity, slotIndex, "%s", text);
    }
}

////////////////////////////////////////////////////////////////////////////////

// The first line of each file, written when the file is opened. The debug log
// thread opens the first file after init, so the level is the saved one, also
// for the records logged before init.
static Record makeHeader(int level, int part) {
    Record header(LEVEL_BASIC, "log");
    header.str("msg", part == 1 ? "Debug log started" : "Debug log continued");
    header.str("firmware", FIRMWARE_VERSION_STRING);
    header.num("debugLevel", level);
    header.num("part", part);
    return header;
}

struct LogFile {
    std::string name;
    // debug_YYYYMMDD_HHMMSS
    std::string session;
    int part = 1;
    uint64_t size = 0;
};

// false if it is not a name made by openFile, e.g. of a file the user renamed
static bool parseFileName(const char *name, LogFile &file) {
    int date;
    int time;
    int length = 0;
    if (sscanf(name, "debug_%8d_%6d%n", &date, &time, &length) != 2 || length != (int)strlen("debug_YYYYMMDD_HHMMSS")) {
        return false;
    }

    file.name = name;
    file.session = file.name.substr(0, length);

    const char *rest = name + length;
    if (*rest == '_') {
        char *end;
        file.part = (int)strtol(rest + 1, &end, 10);
        rest = end;
    }
    return strcmp(rest, ".jsonl") == 0;
}

// Deletes the oldest files of the debug log, so there is room for a new one
// under MAX_TOTAL_SIZE. Not with storage::deleteFile, which tells it to the
// history and the GUI: the debug log depends on neither.
static void deleteOldFiles() {
    std::vector<LogFile> files;
    int numEntries;
    storage::catalog(DEBUG_LOGS_DIR, &files, [](void *param, const storage::CatalogEntry &entry) {
        LogFile file;
        if (entry.type != FILE_TYPE_DIRECTORY && parseFileName(entry.name, file)) {
            file.size = entry.size;
            ((std::vector<LogFile> *)param)->push_back(file);
        }
    }, &numEntries, nullptr);

    // the files of this session are the newest ones, also if the clock was set
    // back
    std::sort(files.begin(), files.end(), [](const LogFile &a, const LogFile &b) {
        bool isCurrentA = a.session == g_state->sessionName;
        bool isCurrentB = b.session == g_state->sessionName;
        return std::tie(isCurrentA, a.session, a.part) < std::tie(isCurrentB, b.session, b.part);
    });

    uint64_t totalSize = 0;
    for (const LogFile &file : files) {
        totalSize += file.size;
    }

    for (const LogFile &file : files) {
        if (totalSize + MAX_FILE_SIZE <= MAX_TOTAL_SIZE) {
            break;
        }
        std::string filePath = std::string(DEBUG_LOGS_DIR) + "/" + file.name;
        std::error_code ec;
        // on Windows a file that is open, e.g. during its download, can't be
        // deleted
        if (std::filesystem::remove(storage::getRealPath(filePath.c_str()), ec)) {
            totalSize -= file.size;
        }
    }
}

static bool isDiskFull() {
    std::error_code ec;
    std::filesystem::space_info space = std::filesystem::space(storage::getRealPath(DEBUG_LOGS_DIR), ec);
    bool isFull = !ec && space.available < MIN_FREE_SPACE;
    if (isFull && !g_state->diskFullReported) {
        fprintf(stderr, "Debug log: not written, less than %d MB free on the disk\n", (int)(MIN_FREE_SPACE / (1024 * 1024)));
    }
    g_state->diskFullReported = isFull;
    return isFull;
}

static bool openFile() {
    if (g_state->file.isOpen()) {
        if (g_state->fileSize < MAX_FILE_SIZE) {
            return true;
        }
        g_state->file.close();
    }

    if (!g_state->sessionName[0]) {
        time_t now = time(nullptr);
        struct tm tm;
#if defined(_WIN32)
        localtime_s(&tm, &now);
#else
        localtime_r(&now, &tm);
#endif
        strftime(g_state->sessionName, sizeof(g_state->sessionName), "debug_%Y%m%d_%H%M%S", &tm);
        g_state->part = 0;
    }

    g_state->part++;

    deleteOldFiles();

    char filePath[MAX_PATH_LENGTH + 1];
    if (g_state->part == 1) {
        snprintf(filePath, sizeof(filePath), "%s/%s.jsonl", DEBUG_LOGS_DIR, g_state->sessionName);
    } else {
        snprintf(filePath, sizeof(filePath), "%s/%s_%d.jsonl", DEBUG_LOGS_DIR, g_state->sessionName, g_state->part);
    }

    if (!g_state->file.open(filePath, storage::File::MODE_APPEND)) {
        // the same part is tried again next time
        g_state->part--;
        if (!g_state->fileErrorReported) {
            g_state->fileErrorReported = true;
            fprintf(stderr, "Debug log: can't open %s\n", filePath);
        }
        return false;
    }
    g_state->fileErrorReported = false;
    g_state->fileSize = g_state->file.size();

    std::string line = makeHeader(g_fileLevel.load(), g_state->part).finish();
    g_state->fileSize += g_state->file.write(line.data(), line.size());

    return true;
}

static uint32_t countRecords(const std::string &lines) {
    return (uint32_t)std::count(lines.begin(), lines.end(), '\n');
}

static void writePending() {
    std::lock_guard<std::mutex> fileLock(g_state->fileMutex);

    std::string lines;
    uint32_t numDropped;
    {
        std::lock_guard<std::mutex> lock(g_state->mutex);
        lines.swap(g_state->pending);
        numDropped = g_state->numDropped;
        g_state->numDropped = 0;
    }

    if (lines.empty() && numDropped == 0) {
        return;
    }

    if (isDiskFull()) {
        // the number of them is logged when there is space again
        std::lock_guard<std::mutex> lock(g_state->mutex);
        g_state->numDropped += numDropped + countRecords(lines);
        return;
    }

    if (numDropped > 0) {
        // the dropped records were logged after the ones in lines, or before
        // them if the disk was full
        Record record(LEVEL_BASIC, "log");
        record.severity("warning");
        record.msg("%u records dropped, more than the debug log can write or no free space on the disk", (unsigned)numDropped);
        lines += record.finish();
    }

    if (!openFile()) {
        // tried again next time
        std::lock_guard<std::mutex> lock(g_state->mutex);
        if (lines.size() + g_state->pending.size() <= MAX_PENDING_SIZE) {
            g_state->pending.insert(0, lines);
        } else {
            g_state->numDropped += countRecords(lines);
        }
        return;
    }

    size_t written = g_state->file.write(lines.data(), lines.size());
    g_state->fileSize += written;
    if (written != lines.size() || !g_state->file.sync()) {
        // the same part is opened again next time
        g_state->file.close();
        g_state->part--;
    }
}

static void threadMain() {
    while (true) {
        {
            std::unique_lock<std::mutex> lock(g_state->mutex);
            g_state->writeRequested.wait_for(lock, WRITE_PERIOD, [] {
                return g_state->pending.size() >= WRITE_THRESHOLD;
            });
        }

        writePending();
    }
}

void flush() {
    writePending();
}

} // namespace debug_log
} // namespace eez
