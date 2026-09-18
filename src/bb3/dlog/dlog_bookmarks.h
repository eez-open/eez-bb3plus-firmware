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

// The bookmarks of a recording. While recording they are written to two
// files next to the DLOG file, <file>.dlog-bi (the index) and <file>.dlog-bt
// (the texts); at the end both are appended to the DLOG file (see the
// format in dlog_file.h) and deleted. Used by dlog_record, in the background
// thread.

#include <stddef.h>
#include <stdint.h>

#include <bb3/storage/file.h>

namespace eez {
namespace dlog_bookmarks {

// A new recording into the file.
void start(const char *dlogFilePath);

// A bookmark at the row.
void log(uint32_t row, const char *text, size_t textLen);

// Appends the bookmarks to the DLOG file after the rows (dataEnd) and writes
// their number at bookmarksSizeFieldOffset. Nothing if there are none.
void finish(storage::File &dlogFile, uint32_t bookmarksSizeFieldOffset, uint32_t dataEnd);

} // namespace dlog_bookmarks
} // namespace eez
