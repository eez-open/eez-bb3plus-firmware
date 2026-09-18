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

#include <eez/core/util.h>

#include <bb3/firmware.h>
#include <bb3/dlog/dlog_bookmarks.h>
#include <bb3/dlog/dlog_file.h>
#include <bb3/event_queue.h>
#include <bb3/memory.h>
#include <bb3/storage/storage.h>
#include <bb3/storage/file.h>

namespace eez {
namespace dlog_bookmarks {

static const uint32_t COPY_CHUNK_SIZE = 64 * 1024;

static char g_dlogFilePath[MAX_PATH_LENGTH + 1];
static bool g_filesOpened;
// a write failed, the bookmarks are not complete
static bool g_error;
static storage::File g_indexFile;
static storage::File g_textFile;

static void getFilePath(char *filePath, const char *extension) {
    stringCopy(filePath, MAX_PATH_LENGTH, g_dlogFilePath);
    stringAppendString(filePath, MAX_PATH_LENGTH, extension);
}

static void reportError(int16_t eventId) {
    if (!g_error) {
        g_error = true;
        event_queue::pushEvent(eventId);
    }
}

void start(const char *dlogFilePath) {
    stringCopy(g_dlogFilePath, sizeof(g_dlogFilePath), dlogFilePath);
    g_filesOpened = false;
    g_error = false;
}

void log(uint32_t row, const char *text, size_t textLen) {
    if (g_error) {
        return;
    }

    if (!g_filesOpened) {
        char filePath[MAX_PATH_LENGTH];

        getFilePath(filePath, ".dlog-bi");
        if (!g_indexFile.open(filePath, storage::File::MODE_CREATE)) {
            reportError(event_queue::EVENT_ERROR_DLOG_FILE_OPEN_ERROR);
            return;
        }

        getFilePath(filePath, ".dlog-bt");
        if (!g_textFile.open(filePath, storage::File::MODE_CREATE)) {
            g_indexFile.close();
            reportError(event_queue::EVENT_ERROR_DLOG_FILE_OPEN_ERROR);
            return;
        }

        g_filesOpened = true;
    }

    uint32_t entry[2] = { row, (uint32_t)g_textFile.size() };
    if (g_indexFile.write(entry, sizeof(entry)) != sizeof(entry)) {
        reportError(event_queue::EVENT_ERROR_DLOG_WRITE_ERROR);
    }
    g_indexFile.sync();

    if (textLen > dlog_file::MAX_BOOKMARK_TEXT_LEN) {
        textLen = dlog_file::MAX_BOOKMARK_TEXT_LEN;
    }
    if (g_textFile.write(text, textLen) != textLen) {
        reportError(event_queue::EVENT_ERROR_DLOG_WRITE_ERROR);
    }
    g_textFile.sync();
}

// Appends the side file to the DLOG file and deletes it.
static bool appendFile(storage::File &dlogFile, storage::File &file, const char *extension) {
    file.close();

    char filePath[MAX_PATH_LENGTH];
    getFilePath(filePath, extension);

    if (!file.open(filePath, storage::File::MODE_READ)) {
        return false;
    }

    uint32_t fileSize = (uint32_t)file.size();
    bool ok = true;
    for (uint32_t i = 0; ok && i < fileSize; i += COPY_CHUNK_SIZE) {
        uint32_t n = MIN(COPY_CHUNK_SIZE, fileSize - i);
        // the recording is finished, its buffer is free
        ok = file.read(DLOG_RECORD_BUFFER, n) == n && dlogFile.write(DLOG_RECORD_BUFFER, n) == n;
    }

    file.close();
    storage::deleteFile(filePath, nullptr);

    return ok;
}

void finish(storage::File &dlogFile, uint32_t bookmarksSizeFieldOffset, uint32_t dataEnd) {
    if (!g_filesOpened) {
        return;
    }
    g_filesOpened = false;

    uint32_t textSize = (uint32_t)g_textFile.size();
    uint32_t bookmarksSize = (uint32_t)(g_indexFile.size() / dlog_file::NUM_BYTES_PER_BOOKMARK_IN_INDEX);

    bool ok = dlogFile.seek(bookmarksSizeFieldOffset) &&
        dlogFile.write(&bookmarksSize, sizeof(bookmarksSize)) == sizeof(bookmarksSize) &&
        dlogFile.seek(dataEnd) &&
        appendFile(dlogFile, g_indexFile, ".dlog-bi");

    if (ok) {
        // the end of the last text
        uint32_t entry[2] = { 0, textSize };
        ok = dlogFile.write(entry, sizeof(entry)) == sizeof(entry);
    }

    if (ok) {
        ok = appendFile(dlogFile, g_textFile, ".dlog-bt");
    } else {
        g_textFile.close();
    }

    if (!ok) {
        reportError(event_queue::EVENT_ERROR_DLOG_WRITE_ERROR);
    }
}

} // namespace dlog_bookmarks
} // namespace eez
