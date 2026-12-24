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

/* The files of the summary

A source (a module or BB3+ itself) has a file for each UTC day and level, in the
folder samples/<source>/summary of the history folder:

    20261222.1s     the records of a second
    20261222.1m     of a minute
    20261222.1h     of an hour

The data chunks (chunk_file.h) are CHUNK_RECORDS: Records of the field, one after
the other in time. The first starts at ChunkHeader::time, UTC, seconds since
1970.

The records of a field are in the order they were recorded. The time can go back
(the clock was changed), and there can be more records of the same time (e.g.
BB3+ was restarted in that minute): a reader adds them together (addRecord).
*/

#include <stdint.h>

#include <functional>
#include <string>
#include <vector>

#include <bb3/history/chunk_file.h>
#include <bb3/history/summary.h>

namespace eez {
namespace history {

// "<folder>/20261222.1s"
std::string getSummaryFilePath(const std::string &folder, int64_t day, int level);
// The day and the level of a file name, false if it isn't a summary file.
bool parseSummaryFileName(const std::string &name, int64_t &day, int &level);
// The days in the folder with a file of the level, the oldest first.
std::vector<int64_t> getSummaryDays(const std::string &folder, int level);

// Adds records to a file.
class SummaryWriter {
public:
    // Opens the file, or makes it. The damaged end of the file is cut off.
    // False if it can't be written or is of another version.
    bool open(const std::string &path, int64_t day, uint32_t period, const SourceInfo &source);
    bool isOpen() const {
        return m_file.isOpen();
    }
    // Adds the records, count consecutive ones from the time.
    bool write(const FieldInfo &field, int64_t time, const Record *records, uint32_t count);
    // Writes everything to the disk.
    bool sync() {
        return m_file.sync();
    }
    void close() {
        m_file.close();
    }

private:
    ChunkWriter m_file;
};

struct SummaryReader {
    std::function<void(const SourceInfo &source)> onSource;
    std::function<void(const FieldInfo &field)> onField;
    // consecutive records from the time
    std::function<void(const FieldInfo &field, int64_t time, const Record *records, uint32_t count)> onRecords;
    // false: onRecords is not called for these records, they are not read and not
    // checked for damage. Empty: all of them are read.
    std::function<bool(const FieldInfo &field, int64_t time, uint32_t count)> wantsRecords;
};

// Reads the file up to the first damaged chunk. False if there is no such file or
// it is of another version. The callbacks can be empty.
bool readSummaryFile(const std::string &path, const SummaryReader &reader);

// Makes the minute and hour files of the day again from the second file, after
// a power cut: their last records were not written yet.
bool rebuildLevels(const std::string &folder, int64_t day);

} // namespace history
} // namespace eez
