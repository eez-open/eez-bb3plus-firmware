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

#include <algorithm>
#include <mutex>

#include <bb3/dlog/dlog_bookmarks.h>
#include <bb3/dlog/dlog_file.h>

namespace eez {
namespace dlog_bookmarks {

static std::mutex g_liveBookmarksMutex;
static std::vector<Bookmark> g_liveBookmarks;

void start() {
    std::lock_guard<std::mutex> lock(g_liveBookmarksMutex);
    g_liveBookmarks.clear();
}

void log(uint32_t row, const std::string &text) {
    std::lock_guard<std::mutex> lock(g_liveBookmarksMutex);
    g_liveBookmarks.push_back({ row, dlog_file::cutText(text, dlog_file::MAX_BOOKMARK_TEXT_LEN) });
}

std::vector<Bookmark> getLiveBookmarks(double first, double end) {
    std::lock_guard<std::mutex> lock(g_liveBookmarksMutex);
    std::vector<Bookmark> bookmarks;
    for (const auto &bookmark : g_liveBookmarks) {
        if (bookmark.row >= first && bookmark.row < end) {
            bookmarks.push_back(bookmark);
        }
    }
    return bookmarks;
}

struct IndexEntry {
    uint32_t row;
    uint32_t textOffset;
};
static_assert(sizeof(IndexEntry) == dlog_file::NUM_BYTES_PER_BOOKMARK_IN_INDEX, "IndexEntry");

bool readBookmarks(storage::File &file, uint64_t indexOffset, uint32_t numBookmarks, double first, double end,
                   size_t maxCount, std::vector<Bookmark> &bookmarks) {
    if (numBookmarks == 0) {
        return true;
    }
    // the last entry has the end of the last text
    uint64_t textsOffset = indexOffset + ((uint64_t)numBookmarks + 1) * sizeof(IndexEntry);
    if (textsOffset > file.size()) {
        return false;
    }

    // the first one of the range
    uint32_t low = 0;
    uint32_t high = numBookmarks;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        IndexEntry entry;
        if (!file.seek((size_t)(indexOffset + (uint64_t)middle * sizeof(entry))) || file.read(&entry, sizeof(entry)) != sizeof(entry)) {
            return false;
        }
        if (entry.row < first) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }

    std::vector<IndexEntry> entries(std::min<size_t>(numBookmarks - low, maxCount) + 1);
    size_t size = entries.size() * sizeof(IndexEntry);
    if (!file.seek((size_t)(indexOffset + (uint64_t)low * sizeof(IndexEntry))) || file.read(entries.data(), size) != size) {
        return false;
    }
    for (size_t i = 0; i + 1 < entries.size() && entries[i].row < end; i++) {
        // a longer text of another program is cut
        char text[128];
        uint32_t length = std::min<uint32_t>(entries[i + 1].textOffset - entries[i].textOffset, sizeof(text));
        if (!file.seek((size_t)(textsOffset + entries[i].textOffset)) || file.read(text, length) != length) {
            return false;
        }
        bookmarks.push_back({ entries[i].row, std::string(text, length) });
    }
    return true;
}

bool write(storage::File &file, const std::vector<Bookmark> &bookmarks) {
    if (bookmarks.empty()) {
        return true;
    }
    std::vector<IndexEntry> index;
    std::string texts;
    for (const auto &bookmark : bookmarks) {
        index.push_back({ bookmark.row, (uint32_t)texts.size() });
        texts += dlog_file::cutText(bookmark.text, dlog_file::MAX_BOOKMARK_TEXT_LEN);
    }
    // the end of the last text
    index.push_back({ 0, (uint32_t)texts.size() });
    size_t size = index.size() * sizeof(IndexEntry);
    return file.write(index.data(), size) == size && file.write(texts.data(), texts.size()) == texts.size();
}

} // namespace dlog_bookmarks
} // namespace eez
