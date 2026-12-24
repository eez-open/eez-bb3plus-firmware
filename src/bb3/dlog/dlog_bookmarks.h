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

#pragma once

// The bookmarks of a recording. While it runs they are here, also for the history page; at the end they
// are written to the DLOG file, after its rows (see the format in dlog_file.h).

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#include <bb3/storage/file.h>

namespace eez {
namespace dlog_bookmarks {

struct Bookmark {
    uint32_t row;
    std::string text;
};

// Used by recording_file, in its thread: a new recording, and a bookmark of it at the row.
void start();
void log(uint32_t row, const std::string &text);
// All of them at the position of the file, after the rows. In the order of the rows; a text longer than
// MAX_BOOKMARK_TEXT_LEN is cut. False on a write error.
bool write(storage::File &dlogFile, const std::vector<Bookmark> &bookmarks);

// The ones of the recording in progress in first <= row < end, any thread.
std::vector<Bookmark> getLiveBookmarks(double first, double end);
// The ones of a finished file, at most maxCount. indexOffset: the end of its rows.
bool readBookmarks(storage::File &dlogFile, uint64_t indexOffset, uint32_t numBookmarks, double first, double end,
                   size_t maxCount, std::vector<Bookmark> &bookmarks);

} // namespace dlog_bookmarks
} // namespace eez
