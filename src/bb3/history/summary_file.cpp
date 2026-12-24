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

#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <filesystem>
#include <system_error>

#include <bb3/history/summary_file.h>

namespace eez {
namespace history {

static const char *const LEVEL_EXTENSIONS[NUM_LEVELS] = { ".1s", ".1m", ".1h" };

////////////////////////////////////////////////////////////////////////////////

std::string getSummaryFilePath(const std::string &folder, int64_t day, int level) {
    int year;
    unsigned month, dayOfMonth;
    getDate(floorTime(day, SECONDS_PER_DAY) / SECONDS_PER_DAY, year, month, dayOfMonth);
    char name[48];
    snprintf(name, sizeof(name), "/%04d%02u%02u%s", year, month, dayOfMonth, LEVEL_EXTENSIONS[level]);
    return folder + name;
}

bool parseSummaryFileName(const std::string &name, int64_t &day, int &level) {
    if (name.size() != 11 || name.find_first_not_of("0123456789") != 8) {
        return false;
    }
    int year = atoi(name.substr(0, 4).c_str());
    unsigned month = (unsigned)atoi(name.substr(4, 2).c_str());
    unsigned dayOfMonth = (unsigned)atoi(name.substr(6, 2).c_str());
    if (month < 1 || month > 12 || dayOfMonth < 1 || dayOfMonth > 31) {
        return false;
    }
    for (level = 0; level < NUM_LEVELS; level++) {
        if (name.compare(8, std::string::npos, LEVEL_EXTENSIONS[level]) == 0) {
            day = getDays(year, month, dayOfMonth) * SECONDS_PER_DAY;
            return true;
        }
    }
    return false;
}

std::vector<int64_t> getSummaryDays(const std::string &folder, int level) {
    std::vector<int64_t> days;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(std::filesystem::u8path(folder), ec), end; !ec && it != end; it.increment(ec)) {
        int64_t day;
        int fileLevel;
        if (parseSummaryFileName(it->path().filename().u8string(), day, fileLevel) && fileLevel == level) {
            days.push_back(day);
        }
    }
    std::sort(days.begin(), days.end());
    return days;
}

////////////////////////////////////////////////////////////////////////////////

bool SummaryWriter::open(const std::string &path, int64_t day, uint32_t period, const SourceInfo &source) {
    return m_file.open(path, FILE_SUMMARY, day, period, source);
}

bool SummaryWriter::write(const FieldInfo &field, int64_t time, const Record *records, uint32_t count) {
    return m_file.write(field, CHUNK_RECORDS, time, records, count * (uint32_t)sizeof(Record));
}

bool readSummaryFile(const std::string &path, const SummaryReader &reader) {
    ChunkReader chunks;
    chunks.onSource = reader.onSource;
    chunks.onField = reader.onField;
    std::vector<uint8_t> data;
    chunks.onChunk = [&](const FieldInfo &field, uint16_t type, int64_t time, ChunkPayload &payload) {
        uint32_t count = payload.getLength() / (uint32_t)sizeof(Record);
        if (type == CHUNK_RECORDS && reader.onRecords && (!reader.wantsRecords || reader.wantsRecords(field, time, count)) &&
            payload.readAll(data)) {
            reader.onRecords(field, time, (const Record *)data.data(), count);
        } else if (type == CHUNK_RECORDS && !reader.onRecords && reader.wantsRecords) {
            reader.wantsRecords(field, time, count);
        }
    };
    return readChunkFile(path, FILE_SUMMARY, chunks);
}

////////////////////////////////////////////////////////////////////////////////

bool rebuildLevels(const std::string &folder, int64_t day) {
    std::string secondsPath = getSummaryFilePath(folder, day, 0);
    bool result = true;

    for (int level = 1; level < NUM_LEVELS; level++) {
        std::string path = getSummaryFilePath(folder, day, level);
        std::string newPath = path + ".new";
        std::error_code ec;
        std::filesystem::remove(std::filesystem::u8path(newPath), ec);

        SourceInfo source;
        std::vector<std::pair<FieldInfo, Rollup>> fields;
        SummaryWriter writer;
        bool ok = true;

        SummaryReader reader;
        reader.onSource = [&](const SourceInfo &source_) {
            source = source_;
            ok = writer.open(newPath, day, LEVEL_PERIODS[level], source);
        };
        reader.onField = [&](const FieldInfo &field) {
            fields.emplace_back(field, Rollup(LEVEL_PERIODS[level], field.bits > 0));
        };
        reader.onRecords = [&](const FieldInfo &field, int64_t time, const Record *records, uint32_t count) {
            for (auto &entry : fields) {
                if (!entry.first.isSame(field)) {
                    continue;
                }
                for (uint32_t i = 0; i < count; i++) {
                    TimedRecord finished;
                    if (entry.second.add({ time + i, records[i] }, finished)) {
                        ok = writer.write(field, finished.time, &finished.record, 1) && ok;
                    }
                }
                break;
            }
        };
        if (!readSummaryFile(secondsPath, reader) || !writer.isOpen()) {
            return false;
        }
        for (auto &entry : fields) {
            TimedRecord finished;
            if (entry.second.take(finished)) {
                ok = writer.write(entry.first, finished.time, &finished.record, 1) && ok;
            }
        }
        ok = writer.sync() && ok;
        writer.close();
        if (ok) {
            std::filesystem::rename(std::filesystem::u8path(newPath), std::filesystem::u8path(path), ec);
        }
        if (!ok || ec) {
            std::filesystem::remove(std::filesystem::u8path(newPath), ec);
            result = false;
        }
    }

    return result;
}

} // namespace history
} // namespace eez
