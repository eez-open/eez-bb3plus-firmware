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

/* A time range of the field history as a DLOG file (dlog_file.h)

A column for each field and for each bit of a bit field, a row for each period. A row
has the average of the samples in it, or the sample at its middle if the samples are not
shorter than the rows; a bit is 1 if it was 1 at any time of the row. Where there are no
samples it is NAN, a bit 0.

Or the rows are made of the samples of a recording (useSamples), as those of a DLOG file that is made along
with it (row_maker.h).

It is written in steps, so the history thread does its other work meanwhile. */

#include <math.h>
#include <stdint.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <bb3/dlog/dlog_file.h>
#include <bb3/history/history.h>
#include <bb3/history/row_maker.h>
#include <bb3/storage/file.h>

namespace eez {
namespace history {

class DlogExport {
public:
    struct ExportField {
        FieldInfo info;
        // of a bit field, -1: a column for each bit
        int bit = -1;
        std::string moduleName;
        // Source::id
        int64_t sourceId = 0;
        // as DlogItem::slotIndex, -1: its module is not in BB3+ now
        int slotIndex = -1;
        int fieldIndex = 0;
        // the full range, the same: not known
        float rangeMin = 0;
        float rangeMax = 0;

        int getNumColumns() const {
            return bit == -1 && info.bits > 0 ? info.bits : 1;
        }
        int getFirstBit() const {
            return bit == -1 ? 0 : bit;
        }
    };

    // The column of the field, or of its bit: all but the range if it is not known (min > max).
    static void setYAxis(dlog_file::YAxis &yAxis, const ExportField &field, int bit = 0);

    // Gives the points of getData of the field, more than MAX_DATA_POINTS too.
    typedef std::function<bool(size_t field, double from, double to, uint32_t maxPoints, std::vector<DataPoint> &data)> ReadData;

    // Gives the samples of the field with from <= time < to, of a bit field its bits. Without
    // Block::stream and reading.
    typedef std::function<bool(size_t field, double from, double to, std::vector<Block> &blocks)> ReadSamples;

    // The most columns a file can have.
    static const size_t MAX_COLUMNS = MAX_NUM_OF_Y_AXES;
    static const uint64_t MAX_FILE_SIZE = UINT32_MAX;

    // The shortest and the longest period of the samples in the range.
    struct SamplePeriods {
        double shortest = 1;
        double longest = 1;
        // Each row is made of the samples themselves. Otherwise, as there are none or a row is not shorter than a
        // second, of points as short as MAX_POINT_LENGTH.
        bool isEverySampleNeeded = false;
    };

    // the comment of the file, empty: what it is
    DlogExport(const std::string &filePath, const std::string &comment, double from, double to, double period, const SamplePeriods &samplePeriods,
               const std::vector<ExportField> &fields, ReadData readData);
    // deletes the file if it is not finished
    ~DlogExport();

    // Before start. The time of the first row on the axis of the file, 0 if it is not set.
    void setAxisStart(double time);
    // Before start. The rows are the samples of the fastest field, m_period is their period.
    void useSamples(ReadSamples readSamples);

    // of the whole file, without the bookmarks
    uint64_t getFileSize() const;

    // Makes the file. False on an error, as the next ones.
    bool start();
    // Writes the next rows.
    bool step();
    bool isLastRowWritten() const {
        return m_readSamples ? m_rowMaker && m_rowMaker->isFinished() : m_row == m_numRows;
    }
    // After the last row, the bookmarks in the order of their time.
    bool finish(const std::vector<Event> &bookmarks);

    const std::string &getFilePath() const {
        return m_filePath;
    }
    double getPeriod() const {
        return m_period;
    }
    // of the header of the file
    const dlog_file::Parameters &getParameters() const {
        return *m_parameters;
    }
    double getProgress() const {
        return m_numRows > 0 ? std::min((double)m_row / m_numRows, 1.0) : 1;
    }

private:
    std::string m_filePath;
    std::string m_comment;
    double m_from;
    double m_to;
    double m_period;
    SamplePeriods m_samplePeriods;
    uint64_t m_numRows;
    uint64_t m_row = 0;
    std::vector<ExportField> m_fields;
    ReadData m_readData;

    ReadSamples m_readSamples;
    std::unique_ptr<RowMaker> m_rowMaker;
    // the samples before it were read
    double m_readTime = 0;
    // of each field, what comes after its last block
    struct NextSample {
        uint32_t stream = 0;
        int64_t reading = 0;
        double time = NAN;
        double period = 0;
    };
    std::vector<NextSample> m_nextSamples;

    std::unique_ptr<dlog_file::Parameters> m_parameters;
    uint32_t m_rowSize = 0;
    // of a step
    uint32_t m_stepRows = 0;
    dlog_file::Writer m_writer;
    std::vector<uint8_t> m_buffer;
    storage::File m_file;
    bool m_isWriteError = false;
    bool m_created = false;
    bool m_finished = false;

    void initColumns();
    void setAxisEnd();
    bool stepGrid();
    bool stepSamples();
    void startRowMaker(const std::vector<std::vector<Block>> &blocks);
    // A value for each field, NAN: none. Of a bit field all its bits.
    void writeRow(const float *values);
    bool flushRows();
    // the header with the number of rows and bookmarks, at the start of the file
    bool writeHeader(uint32_t numRows, uint32_t numBookmarks);
};

} // namespace history
} // namespace eez
