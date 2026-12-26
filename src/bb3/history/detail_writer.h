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

// Writes samples to the detail files (detail_file.h) of a rule or of a recording, one file after
// the other. The history thread only.

#include <string>
#include <vector>

#include <bb3/history/chunk_file.h>
#include <bb3/history/database.h>
#include <bb3/history/detail_file.h>
#include <bb3/history/detail_recorder.h>
#include <bb3/history/sample_times.h>

namespace eez {
namespace history {

// The time of the next samples is corrected by the sync pulses all the time. A bigger step
// (seconds) starts a new chunk.
static const double MAX_DETAIL_TIME_STEP = 0.02;

class DetailWriter {
public:
    // The files are in the folder of the history folder. sourceId, rule and recordingId of file
    // are the ones of the files, the rest is set here.
    DetailWriter(const std::string &historyFolder, const std::string &folder, const DetailFile &file, const SourceInfo &source,
                 const std::vector<FieldInfo> &fields);

    // The functions return false on a write error: the samples are lost.

    // Adds samples (the time: Block::time + utcOffset). The ones before them are written if they
    // can't be together in a chunk.
    bool add(int field, const Block &samples);
    // The next samples of the field don't follow the last ones.
    void skip(int field);
    // Writes samples as they are in another file.
    bool copy(int field, double time, double period, double realPeriod, const std::vector<float> &samples, bool continues,
              const std::vector<SampleRange> &ranges);

    // The samples of the field that were added and are not in the file yet, false if there are none.
    bool getUnwritten(const FieldInfo &info, UnwrittenSamples &unwritten) const;
    // The end of the last one of all the added samples (UTC), 0 if there are none.
    double getEnd() const;
    // The time (UTC) of the samples in the open file and of the ones that are not written yet, false: none.
    bool getTimeRange(double &from, double &to) const;
    // The same of a field.
    bool getTimeRange(const FieldInfo &info, double &from, double &to) const;
    // The file can be read, up to getUnwritten.
    bool flushFile();
    // Writes the added samples to the file, it can be read up to here.
    bool flush();
    // Writes everything to the disk. The next samples are added to the same file.
    bool sync();
    // The same, the next samples go to a new file.
    bool finish();
    // They go to a new file. (not written samples stay)
    void close();

    bool isOpen() const {
        return m_writer.isOpen();
    }
    // Samples were written to the file since the last call.
    bool takeChanged() {
        bool isChanged = m_isChanged;
        m_isChanged = false;
        return isChanged;
    }
    // the last file, its path is empty if there was none
    const DetailFile &getFile() const {
        return m_file;
    }
    // the monotonic time the file was opened
    double getOpenTime() const {
        return m_openTime;
    }

private:
    // the samples not written yet
    struct Field {
        FieldInfo info;
        double time = 0; // UTC
        double period = 0;
        std::vector<float> samples;
        std::vector<SampleRange> ranges;
        // of the first one of each block of them
        std::vector<SampleTime> times;
        // DETAIL_FLAG_CONTINUES of these samples, and if the next ones can continue the last
        // ones
        bool continues = false;
        bool canContinue = false;
    };

    std::string m_historyFolder;
    std::string m_folder;
    SourceInfo m_source;
    std::vector<Field> m_fields;
    ChunkWriter m_writer;
    DetailFile m_file;
    double m_openTime = 0;
    bool m_isChanged = false;

    static double getTime(const Field &field, double &realPeriod);
    bool write(Field &field);
    bool writeSamples(Field &field, double time, double period, double realPeriod, const std::vector<float> &samples, bool continues,
                      const std::vector<SampleRange> &ranges);
    bool finishWrite();
};

} // namespace history
} // namespace eez
