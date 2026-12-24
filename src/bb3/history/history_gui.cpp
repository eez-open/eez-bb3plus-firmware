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

#include <string.h>

#include <mutex>
#include <vector>

#include <eez/core/util.h>

#include <bb3/firmware.h>
#include <bb3/dlog/dlog_file.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/data.h>
#include <bb3/history/history_gui.h>
#include <bb3/history/history_view.h>
#include <bb3/storage/storage.h>

namespace eez {
namespace gui {
namespace history_gui {

using history::Result;

static std::mutex g_callbacksMutex;
static std::vector<std::function<void()>> g_callbacks;

void callInGui(const std::function<void()> &callback) {
    std::lock_guard<std::mutex> lock(g_callbacksMutex);
    g_callbacks.push_back(callback);
}

void tick() {
    std::vector<std::function<void()>> callbacks;
    {
        std::lock_guard<std::mutex> lock(g_callbacksMutex);
        callbacks.swap(g_callbacks);
    }
    for (const auto &callback : callbacks) {
        callback();
    }
}

Value makeText(const std::string &text, uint32_t id) {
    return Value::makeStringRef(text.c_str(), -1, id);
}

Value makeFittedText(const std::string &text, uint32_t id) {
    Value value = makeText(text, id);
    value.options |= STRING_OPTIONS_SMALLER_FONT;
    return value;
}

const char *getErrorText(Result result) {
    switch (result) {
    case history::RESULT_OFF: return "The history is off";
    case history::RESULT_NOT_FOUND: return "It is not in the history";
    case history::RESULT_PROTECTED: return "A part of the time is protected, remove the protection first";
    case history::RESULT_BUSY: return "Another recording or file is being saved";
    case history::RESULT_TOO_BIG: return "It would be too big, choose a shorter time";
    case history::RESULT_DISK_FULL: return "There is not enough space on the disk";
    default: return "The history can't be read or changed";
    }
}

void showError(Result result) {
    g_deviceAppContext.errorMessage(getErrorText(result));
}

void run(const std::function<Result()> &function, const std::function<void(Result result)> &onDone) {
    bool ok = history::post("", [function, onDone]() {
        Result result = function();
        callInGui([result, onDone]() { onDone(result); });
    });
    if (!ok) {
        onDone(history::RESULT_OFF);
    }
}

void ask(const std::string &question, void (*yes)()) {
    static char g_text[256];
    stringCopy(g_text, sizeof(g_text), question.c_str());
    areYouSureWithMessage(g_text, yes);
}

std::string formatSize(uint64_t size) {
    char text[32];
    formatBytes(size, text, sizeof(text));
    return text;
}

std::string getRecordingFilePath(const std::string &name) {
    static const size_t MAX_FILE_NAME_LENGTH = 100;
    std::string fileName = dlog_file::cutText(name, MAX_FILE_NAME_LENGTH);
    for (char &c : fileName) {
        if ((uint8_t)c < ' ' || strchr("<>:\"/\\|?*", c)) {
            c = '_';
        }
    }
    // (not all the computers can have it at the end)
    while (!fileName.empty() && (fileName.back() == '.' || fileName.back() == ' ')) {
        fileName.pop_back();
    }
    return storage::getFreeFilePath(std::string(RECORDINGS_DIR) + "/" + (fileName.empty() ? "Recording" : fileName) + ".dlog");
}

std::string formatDateAndTime(double time, bool seconds) {
    history::TimeFormat format = history_view::getTimeFormat();
    double now = history::getTime();
    double local = time + history_view::getUtcOffset(time);
    return history::formatDate(local, format, now + history_view::getUtcOffset(now)) + " " + history::formatTime(local, format, 0, seconds);
}

} // namespace history_gui
} // namespace gui
} // namespace eez
