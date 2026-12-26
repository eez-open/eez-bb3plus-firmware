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

#include <algorithm>
#include <chrono>
#include <functional>

#include <bb3/analysis/longest_run.h>
#include <bb3/dlog/recording_data.h>

namespace eez {
namespace dlog_file {

static const uint32_t READ_SIZE = 256 * 1024;
static const uint32_t MAX_SAMPLES_READ_SIZE = 1024 * 1024;

RecordingData::RecordingData(const RowLayout &layout, std::unique_ptr<RowReader> reader, size_t maxBlocksSize)
    : m_layout(layout), m_reader(std::move(reader)),
      m_maxBlocks(std::max<size_t>(maxBlocksSize / sizeof(Block) / layout.getNumColumns(), 2)) {
}

void RecordingData::setReader(std::unique_ptr<RowReader> reader) {
    m_reader = std::move(reader);
}

void RecordingData::setNumRows(uint32_t numRows) {
    m_numRows = numRows;
    if (m_numBlocks == 0) {
        // the length is known from the start: no blocks to join later
        while (m_numRows / m_blockRows > m_maxBlocks) {
            m_blockRows *= 2;
        }
    }
}

const uint8_t *RecordingData::readRows(uint32_t first, uint32_t maxCount, uint32_t &count) {
    if (first < m_rowsFirst || first >= m_rowsFirst + m_rowsCount) {
        uint32_t rowSize = m_layout.getRowSize();
        uint32_t size = std::max(std::min(READ_SIZE / rowSize, m_numRows - first), 1u);
        m_rows.resize((size_t)size * rowSize);
        m_rowsCount = 0;
        if (!m_reader->read(first, size, m_rows.data())) {
            return nullptr;
        }
        m_rowsFirst = first;
        m_rowsCount = size;
    }
    count = std::min(maxCount, m_rowsFirst + m_rowsCount - first);
    return m_rows.data() + (size_t)(first - m_rowsFirst) * m_layout.getRowSize();
}

bool RecordingData::addRows(int column, uint32_t first, uint32_t end, ColumnSum &sum) {
    while (first < end) {
        uint32_t count;
        const uint8_t *rows = readRows(first, end - first, count);
        if (!rows) {
            return false;
        }
        m_layout.add(rows, count, column, sum);
        first += count;
    }
    return true;
}

void RecordingData::addBlock(const Block &block, ColumnSum &sum) {
    if (block.count > 0) {
        sum.min = fminf(sum.min, block.min);
        sum.max = fmaxf(sum.max, block.max);
        sum.sum += (double)block.average * block.count;
        sum.count += block.count;
    }
}

RecordingData::Block RecordingData::makeBlock(const ColumnSum &sum) {
    return { sum.min, sum.max, sum.count > 0 ? (float)(sum.sum / sum.count) : NAN, sum.count };
}

// Two and two blocks become one, a last odd one is made again.
void RecordingData::joinBlocks() {
    int numColumns = m_layout.getNumColumns();
    m_numBlocks /= 2;
    m_blockRows *= 2;
    for (uint32_t i = 0; i < m_numBlocks; i++) {
        for (int column = 0; column < numColumns; column++) {
            ColumnSum sum;
            addBlock(m_blocks[(size_t)2 * i * numColumns + column], sum);
            addBlock(m_blocks[((size_t)2 * i + 1) * numColumns + column], sum);
            m_blocks[(size_t)i * numColumns + column] = makeBlock(sum);
        }
    }
    m_blocks.resize((size_t)m_numBlocks * numColumns);
}

bool RecordingData::update(double maxTime) {
    auto start = std::chrono::steady_clock::now();
    int numColumns = m_layout.getNumColumns();
    std::vector<ColumnSum> sums(numColumns);
    while (m_numRows / m_blockRows > m_numBlocks) {
        if (m_numBlocks >= m_maxBlocks) {
            joinBlocks();
            continue;
        }
        std::fill(sums.begin(), sums.end(), ColumnSum());
        uint32_t row = m_numBlocks * m_blockRows;
        uint32_t end = row + m_blockRows;
        while (row < end) {
            uint32_t count;
            const uint8_t *rows = readRows(row, end - row, count);
            if (!rows) {
                // nothing more can be read
                m_numRows = m_numBlocks * m_blockRows;
                return true;
            }
            for (int column = 0; column < numColumns; column++) {
                m_layout.add(rows, count, column, sums[column]);
            }
            row += count;
        }
        for (const auto &sum : sums) {
            m_blocks.push_back(makeBlock(sum));
        }
        m_numBlocks++;
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() >= maxTime) {
            break;
        }
    }
    return m_numRows / m_blockRows <= m_numBlocks;
}

uint32_t RecordingData::getNumReadyRows() const {
    // the rows after the last whole block are read when they are needed
    return m_numRows / m_blockRows <= m_numBlocks ? m_numRows : m_numBlocks * m_blockRows;
}

uint32_t RecordingData::getPointRows(double rows, uint32_t blockRows) {
    double count = std::clamp(ceil(rows - 1e-6), 1.0, (double)(UINT32_MAX / 2));
    if (count > blockRows) {
        count = ceil(count / blockRows) * blockRows;
    }
    return (uint32_t)count;
}

bool RecordingData::getSum(int column, uint32_t first, uint32_t end, ColumnSum &sum) {
    end = std::min(end, getNumReadyRows());
    if (first >= end) {
        return true;
    }
    uint32_t firstBlock = (uint32_t)(((uint64_t)first + m_blockRows - 1) / m_blockRows);
    uint32_t endBlock = std::min(end / m_blockRows, m_numBlocks);
    if (firstBlock >= endBlock) {
        return addRows(column, first, end, sum);
    }
    if (!addRows(column, first, firstBlock * m_blockRows, sum)) {
        return false;
    }
    size_t numColumns = m_layout.getNumColumns();
    for (uint32_t i = firstBlock; i < endBlock; i++) {
        addBlock(m_blocks[i * numColumns + column], sum);
    }
    return addRows(column, endBlock * m_blockRows, end, sum);
}

bool RecordingData::getLongestRun(int column, uint32_t first, uint32_t end, uint32_t maxCount, uint32_t &runFirst,
                                  std::vector<float> &values, uint64_t &numValues) {
    end = std::min(end, getNumRows());
    first = std::min(first, end);
    values.clear();

    auto readValues = [&](uint32_t from, uint32_t to, std::function<void(const float *values, uint32_t count)> onValues) {
        std::vector<float> buffer;
        while (from < to) {
            uint32_t count;
            const uint8_t *rows = readRows(from, to - from, count);
            if (!rows) {
                return false;
            }
            buffer.resize(count);
            for (uint32_t i = 0; i < count; i++) {
                buffer[i] = m_layout.getValue(rows + (size_t)i * m_layout.getRowSize(), column);
            }
            onValues(buffer.data(), count);
            from += count;
        }
        return true;
    };

    // the rows are read only where the blocks don't tell enough
    analysis::LongestRun run;
    for (uint32_t row = first; row < end;) {
        uint32_t block = row / m_blockRows;
        uint32_t blockEnd = (uint32_t)std::min<uint64_t>(((uint64_t)block + 1) * m_blockRows, end);
        uint32_t count = block < m_numBlocks ? m_blocks[(size_t)block * m_layout.getNumColumns() + column].count : 1;
        if (count == m_blockRows) {
            run.add(blockEnd - row);
        } else if (count == 0) {
            run.addMissing(blockEnd - row);
        } else if (!readValues(row, blockEnd, [&](const float *data, uint32_t n) { run.add(data, n); })) {
            return false;
        }
        row = blockEnd;
    }

    numValues = run.getNumValues();
    uint32_t count = (uint32_t)std::min<uint64_t>(run.getCount(), maxCount);
    runFirst = first + (uint32_t)(run.getFirst() + run.getCount()) - count;
    values.reserve(count);
    return readValues(runFirst, runFirst + count, [&](const float *data, uint32_t n) { values.insert(values.end(), data, data + n); });
}

bool RecordingData::getPoints(int column, uint32_t first, uint32_t end, uint32_t pointRows, std::vector<Point> &points) {
    pointRows = std::max(pointRows, 1u);
    end = std::min(end, getNumReadyRows());
    for (uint64_t row = first - first % pointRows; row < end; row += pointRows) {
        Point point;
        point.row = (uint32_t)row;
        point.numRows = (uint32_t)std::min<uint64_t>(pointRows, m_numRows - row);
        if (!getSum(column, point.row, point.row + point.numRows, point.sum)) {
            return false;
        }
        if (point.sum.count > 0) {
            points.push_back(point);
        }
    }
    return true;
}

////////////////////////////////////////////////////////////////////////////////

RowSampleReader::RowSampleReader(const RowLayout &layout, std::unique_ptr<RowReader> reader, int column, uint32_t first, uint32_t end,
                                 const RowAxis &axis, std::optional<Range> range)
    : m_layout(layout), m_reader(std::move(reader)), m_column(column), m_first(first), m_end(std::max(first, end)), m_axis(axis),
      m_range(range) {
}

uint64_t RowSampleReader::getCount() {
    return m_end - m_first;
}

double RowSampleReader::getPeriod() {
    return m_axis.step;
}

bool RowSampleReader::getRange(float &min, float &max) {
    if (!m_range) {
        Range range = { NAN, NAN };
        bool ok = read([&](const analysis::SampleBlock &block) {
            for (size_t i = 0; i < block.count; i++) {
                range.min = fminf(range.min, block.values[i]);
                range.max = fmaxf(range.max, block.values[i]);
            }
            return true;
        });
        if (!ok) {
            return false;
        }
        m_range = range;
    }
    min = m_range->min;
    max = m_range->max;
    return min <= max;
}

bool RowSampleReader::read(const OnBlock &onBlock) {
    const uint32_t rowSize = m_layout.getRowSize();
    const uint32_t maxRows = std::max(MAX_SAMPLES_READ_SIZE / rowSize, 1u);
    std::vector<uint8_t> rows;
    std::vector<float> values;
    for (uint32_t row = m_first; row < m_end; row += (uint32_t)values.size()) {
        uint32_t count = std::min(maxRows, m_end - row);
        rows.resize((size_t)count * rowSize);
        values.resize(count);
        if (!m_reader->read(row, count, rows.data())) {
            return false;
        }
        for (uint32_t i = 0; i < count; i++) {
            float value = m_layout.getValue(rows.data() + (size_t)i * rowSize, m_column);
            values[i] = isfinite(value) ? value : NAN;
        }
        if (!onBlock({ values.data(), count, m_axis.getPosition(row), m_axis.step, row == m_first })) {
            break;
        }
    }
    return true;
}

} // namespace dlog_file
} // namespace eez
