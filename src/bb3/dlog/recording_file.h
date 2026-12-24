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

/* The DLOG file (dlog_file.h) of the recording in progress

One at a time: of the field history (history/recordings.cpp, the history thread) or of
SENSe:DLOG:TRACe (dlog_record.cpp, the background thread). Only one thread writes it.

The rows go through a ring of the last bytes of the file: write copies the ones that are not saved yet
to the file, and the live view of the recording reads the latest rows from it. */

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#include <bb3/dlog/dlog_bookmarks.h>
#include <bb3/dlog/dlog_file.h>

namespace eez {
namespace recording_file {

// Makes the file with the columns and without rows, an existing one is replaced. The errors of it, and
// the ones of the functions below, are also in the event queue. finalDuration, dataSize, bookmarksSize and
// dataContainsSampleValidityBit are set here.
bool create(const std::string &filePath, const dlog_file::Parameters &parameters);
// Without a recording: so that it is known that it can be made.
bool createEmpty(const std::string &filePath, const dlog_file::Parameters &parameters);

bool isOpen();
const dlog_file::Parameters &getParameters();
uint32_t getNumRows();

// A value per column (0 or 1 for a bit column), NAN: none. False if it can't be written, or the file would
// be too big for the format.
bool writeRow(const float *values);
void logBookmark(uint32_t row, const std::string &text);
// Every tick: the rows to the file if there are enough of them, or it was long ago.
bool write();

// Writes the rest and the fields known only at the end. step: of the horizontal axis.
bool close(double duration, double step);

// A file that was not closed (a power cut): all the rows it has, with the bookmarks. True also if it was closed.
struct TimedBookmark {
    // seconds since the first row
    double time;
    std::string text;
};
bool repair(const std::string &filePath, const std::vector<TimedBookmark> &bookmarks);

////////////////////////////////////////////////////////////////////////////////
// For the history page, any thread. The recording is live until its file is closed.

struct LiveRecording {
    // another one for each recording
    uint32_t id;
    dlog_file::Parameters parameters;
    std::string filePath;
    uint32_t dataOffset;
};
bool isLive();
bool getLiveRecording(LiveRecording &recording);
// the number of rows, false if it is no longer live
bool getLiveRows(uint32_t id, uint32_t &numRows);
// The rows that are not in the file yet, and some before them. False if they are not
// here any more: they are in the file.
bool readLiveRows(uint32_t id, uint32_t first, uint32_t count, uint8_t *rows);
// of the live recording or the last one, empty: there was none
std::string getLatestFilePath();

} // namespace recording_file
} // namespace eez
