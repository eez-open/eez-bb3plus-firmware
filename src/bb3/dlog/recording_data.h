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

// The points and the statistics of the columns of a recording. A long recording
// is read once from the start to the end, into the min, max and average of
// blocks of rows, so its zoomed out points are made without reading it again.
// Used by one thread.

#include <stdint.h>

#include <memory>
#include <optional>
#include <vector>

#include <bb3/analysis/sample_reader.h>
#include <bb3/dlog/dlog_rows.h>

namespace eez {
namespace dlog_file {

class RowReader {
public:
    virtual ~RowReader() {
    }
    // the rows from the first one, all of them or false
    virtual bool read(uint32_t first, uint32_t count, uint8_t *rows) = 0;
};

class RecordingData {
public:
    // the bytes of all the blocks at most
    static const size_t MAX_BLOCKS_SIZE = 64 * 1024 * 1024;
    static const uint32_t MIN_BLOCK_ROWS = 64;

    RecordingData(const RowLayout &layout, std::unique_ptr<RowReader> reader, size_t maxBlocksSize = MAX_BLOCKS_SIZE);

    // the same rows from another place
    void setReader(std::unique_ptr<RowReader> reader);

    // Rows can be added at the end.
    void setNumRows(uint32_t numRows);
    uint32_t getNumRows() const {
        return m_numRows;
    }

    // Makes the next blocks, for about so many seconds. True: all of them are made.
    bool update(double maxTime);
    // The points and the statistics can be made of the rows before this one.
    uint32_t getNumReadyRows() const;
    // the rows of a block, it can get longer when rows are added
    uint32_t getBlockRows() const {
        return m_blockRows;
    }

    // The rows of a point if it should have at least so many: points of whole blocks
    // are made faster.
    static uint32_t getPointRows(double rows, uint32_t blockRows);

    struct Point {
        uint32_t row;
        uint32_t numRows;
        ColumnSum sum;
    };
    // The points of the rows first <= row < end, pointRows in each: they start at the
    // multiples of it, so the first one can start before. Without the ones that have no
    // values. False if the rows can't be read.
    bool getPoints(int column, uint32_t first, uint32_t end, uint32_t pointRows, std::vector<Point> &points);

    bool getSum(int column, uint32_t first, uint32_t end, ColumnSum &sum);

    // The longest part of the rows first <= row < end where each row has a value, the last maxCount
    // rows of it: the first one and the values. numValues: of all the rows with a value. Also of the
    // rows that are not ready, those are read. False if the rows can't be read.
    bool getLongestRun(int column, uint32_t first, uint32_t end, uint32_t maxCount, uint32_t &runFirst, std::vector<float> &values,
                       uint64_t &numValues);

private:
    // as ColumnSum, smaller
    struct Block {
        float min;
        float max;
        float average;
        uint32_t count;
    };

    RowLayout m_layout;
    std::unique_ptr<RowReader> m_reader;
    uint32_t m_numRows = 0;

    size_t m_maxBlocks;
    uint32_t m_blockRows = MIN_BLOCK_ROWS;
    uint32_t m_numBlocks = 0;
    // the columns of the first block, then of the next one
    std::vector<Block> m_blocks;

    // the rows read last
    std::vector<uint8_t> m_rows;
    uint32_t m_rowsFirst = 0;
    uint32_t m_rowsCount = 0;

    // The rows from the first one, at least one and at most maxCount, nullptr on an
    // error.
    const uint8_t *readRows(uint32_t first, uint32_t maxCount, uint32_t &count);
    bool addRows(int column, uint32_t first, uint32_t end, ColumnSum &sum);
    static void addBlock(const Block &block, ColumnSum &sum);
    static Block makeBlock(const ColumnSum &sum);
    void joinBlocks();
};

// The values of a column in the rows first <= row < end, period seconds apart.
class RowSampleReader : public analysis::SampleReader {
public:
    // range: the lowest and the highest value of these rows if it is known (NAN if there are none), otherwise they are
    // read for it
    struct Range {
        float min;
        float max;
    };
    RowSampleReader(const RowLayout &layout, std::unique_ptr<RowReader> reader, int column, uint32_t first, uint32_t end,
                    const RowAxis &axis, std::optional<Range> range = {});

    uint64_t getCount() override;
    double getPeriod() override;
    bool getRange(float &min, float &max) override;
    bool read(const OnBlock &onBlock) override;

private:
    RowLayout m_layout;
    std::unique_ptr<RowReader> m_reader;
    int m_column;
    uint32_t m_first;
    uint32_t m_end;
    RowAxis m_axis;
    std::optional<Range> m_range;
};

} // namespace dlog_file
} // namespace eez
