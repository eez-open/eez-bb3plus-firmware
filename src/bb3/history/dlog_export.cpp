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

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include <eez/core/util.h>

#include <bb3/dlog/dlog_bookmarks.h>
#include <bb3/dlog/dlog_parameters.h>
#include <bb3/history/dlog_export.h>
#include <bb3/history/rows.h>
#include <bb3/storage/storage.h>

namespace eez {
namespace history {

// of a step: at most this many rows and samples of a field
static const uint32_t MAX_STEP_ROWS = 262144;
static const uint32_t MAX_STEP_SAMPLES = 262144;
static const uint32_t MAX_STEP_SIZE = 16 * 1024 * 1024;

// of a step of the samples, and the part at its end that the times of the fields can be wrong, seconds
static const double MIN_STEP_TIME = 0.1;
static const double END_MARGIN = 0.01;
// Samples that go on can have a step in their time: the clock of BB3+ and of the module are not the same.
static const double MAX_TIME_STEP = 0.5;

// of the points that are read if not every sample is needed: rows of a second can start at any time, seconds
static const double MAX_POINT_LENGTH = 0.5;

static const size_t HEADER_BUFFER_SIZE = 64 * 1024;

DlogExport::DlogExport(const std::string &filePath, const std::string &comment, double from, double to, double period,
                       const SamplePeriods &samplePeriods, const std::vector<ExportField> &fields, ReadData readData)
    : m_filePath(filePath), m_comment(comment.empty() ? "Field history" : comment), m_from(from), m_to(to), m_period(period), m_samplePeriods(samplePeriods), m_fields(fields), m_readData(readData) {
    // not one more row because of the rounding
    m_numRows = (uint64_t)std::max(ceil((to - from) / period - 1e-6), 1.0);
    initColumns();
}

DlogExport::~DlogExport() {
    m_file.close();
    if (m_created && !m_finished) {
        storage::deleteFile(m_filePath.c_str(), nullptr);
    }
}

void DlogExport::setYAxis(dlog_file::YAxis &yAxis, const ExportField &field, int bit) {
    int numBits = field.info.bits;
    yAxis.dataType = numBits > 0 ? dlog_file::DATA_TYPE_BIT : dlog_file::DATA_TYPE_FLOAT;
    yAxis.unit = numBits > 0 || field.info.unit == UNIT_UNKNOWN ? UNIT_NONE : (Unit)field.info.unit;
    yAxis.transformScale = 1;
    yAxis.range = { 0, 1 };
    if (numBits == 0) {
        bool isKnown = field.rangeMin < field.rangeMax;
        yAxis.range = { isKnown ? field.rangeMin : INFINITY, isKnown ? field.rangeMax : -INFINITY };
    }
    std::string label = field.info.label.empty() ? field.info.name : field.info.label;
    if (numBits > 0) {
        label += std::to_string(dlog_record::getPinNumber(field.slotIndex, (uint16_t)field.fieldIndex, bit));
    }
    stringCopy(yAxis.label, sizeof(yAxis.label), label.c_str());

    if (field.slotIndex == -1) {
        stringCopy(yAxis.module, sizeof(yAxis.module), field.moduleName.c_str());
        stringCopy(yAxis.slotLabel, sizeof(yAxis.slotLabel), field.moduleName.c_str());
        yAxis.channel = field.info.channel + 1;
        snprintf(yAxis.channelLabel, sizeof(yAxis.channelLabel), "Ch%d", yAxis.channel);
        stringCopy(yAxis.color, sizeof(yAxis.color), field.info.color.c_str());
    } else {
        dlog_record::DlogItem item;
        item.slotIndex = (uint8_t)field.slotIndex;
        item.fieldIndex = (uint16_t)field.fieldIndex;
        item.bit = numBits > 0 ? (uint8_t)bit : dlog_record::DlogItem::BIT_NONE;
        dlog_record::setYAxisNames(yAxis, item, field.info.channel, field.info.color);
    }
}

void DlogExport::initColumns() {
    m_parameters = std::make_unique<dlog_file::Parameters>();
    dlog_file::Parameters &parameters = *m_parameters;
    memset((void *)&parameters, 0, sizeof(parameters));
    stringCopy(parameters.comment, sizeof(parameters.comment), dlog_file::cutText(m_comment, sizeof(parameters.comment) - 1).c_str());
    parameters.startTime = (uint32_t)floor(m_from);
    parameters.xAxis.unit = UNIT_SECOND;
    parameters.xAxis.rowType = dlog_file::ROW_TYPE_INTERVAL;
    setAxisEnd();
    parameters.yAxis.unit = UNIT_UNKNOWN;
    parameters.yAxis.dataType = dlog_file::DATA_TYPE_FLOAT;
    parameters.yAxis.transformScale = 1;

    for (const auto &field : m_fields) {
        parameters.dataContainsSampleValidityBit = parameters.dataContainsSampleValidityBit || field.info.bits > 0;
        for (int i = 0; i < field.getNumColumns(); i++) {
            // the range that is not known: the one of the values, in step
            setYAxis(parameters.yAxes[parameters.numYAxes++], field, field.getFirstBit() + i);
        }
    }

    // as the rows are written in step
    int numBits = parameters.dataContainsSampleValidityBit ? 1 : 0;
    for (const auto &field : m_fields) {
        if (field.info.bits > 0) {
            numBits += field.getNumColumns();
        } else {
            m_rowSize += (numBits + 7) / 8 + sizeof(float);
            numBits = 0;
        }
    }
    m_rowSize += (numBits + 7) / 8;

    double maxRows = floor(MAX_STEP_SAMPLES * m_samplePeriods.shortest / m_period);
    m_stepRows = (uint32_t)std::clamp(maxRows, 1.0, (double)std::min(MAX_STEP_ROWS, MAX_STEP_SIZE / m_rowSize));
    m_stepRows = (uint32_t)std::min((uint64_t)m_stepRows, m_numRows);
}

void DlogExport::setAxisEnd() {
    m_parameters->finalDuration = m_numRows * m_period;
    m_parameters->xAxis.step = (float)m_period;
    m_parameters->xAxis.range.max = (float)(m_parameters->xAxis.range.min + m_parameters->finalDuration);
}

void DlogExport::setAxisStart(double time) {
    m_parameters->xAxis.range.min = (float)time;
    setAxisEnd();
}

void DlogExport::useSamples(ReadSamples readSamples) {
    m_readSamples = readSamples;
    // (the first one can be a little before the start)
    m_readTime = m_from - m_period;
    m_nextSamples.resize(m_fields.size());
}

void DlogExport::startRowMaker(const std::vector<std::vector<Block>> &blocks) {
    // The first row is the first sample: the times in the files are rounded, so it is not always the nearest
    // one to the start.
    double offset = 0;
    bool isBits = true;
    for (size_t i = 0; i < m_fields.size(); i++) {
        if (!blocks[i].empty() && (isBits || m_fields[i].info.bits == 0)) {
            const Block &block = blocks[i].front();
            if (fabs(block.period / m_period - 1) < 1e-4 && fabs(block.time - m_from) < m_period * 0.99) {
                offset = block.time - m_from;
                isBits = m_fields[i].info.bits > 0;
            }
        }
    }

    RowMaker::Parameters parameters;
    parameters.period = m_period;
    parameters.start = m_from + offset;
    parameters.end = m_to + offset;
    parameters.isBlockTimeExact = true;
    for (const auto &field : m_fields) {
        parameters.bits.push_back(field.info.bits > 0);
        parameters.modules.push_back(field.sourceId);
    }
    m_rowMaker = std::make_unique<RowMaker>(parameters);
    m_rowMaker->onRow = [this](const float *values) { writeRow(values); };
}

uint64_t DlogExport::getFileSize() const {
    return HEADER_BUFFER_SIZE + m_numRows * m_rowSize;
}

bool DlogExport::writeHeader(uint32_t numRows, uint32_t numBookmarks) {
    m_writer.setBuffer(m_buffer.data(), (uint32_t)m_buffer.size());
    m_writer.reset();
    m_writer.writeFileHeaderAndMetaFields(*m_parameters);
    memcpy(m_buffer.data() + m_writer.getDataSizeFieldOffset(), &numRows, sizeof(numRows));
    memcpy(m_buffer.data() + m_writer.getBookmarksSizeFieldOffset(), &numBookmarks, sizeof(numBookmarks));
    uint32_t size = m_writer.getDataOffset();
    return m_file.seek(0) && m_file.write(m_buffer.data(), size) == size;
}

bool DlogExport::start() {
    m_buffer.resize(std::max(HEADER_BUFFER_SIZE, (size_t)m_stepRows * m_rowSize));
    m_created = m_file.open(m_filePath.c_str(), storage::File::MODE_CREATE);
    return m_created && writeHeader(0, 0);
}

bool DlogExport::flushRows() {
    uint32_t size = m_writer.getBufferIndex();
    m_isWriteError = m_isWriteError || m_file.write(m_buffer.data(), size) != size;
    m_writer.reset();
    return !m_isWriteError;
}

void DlogExport::writeRow(const float *values) {
    if (m_writer.getBufferIndex() + m_rowSize > m_buffer.size()) {
        flushRows();
    }
    if (m_parameters->dataContainsSampleValidityBit) {
        m_writer.writeBit(std::any_of(values, values + m_fields.size(), [](float value) { return !isnan(value); }));
    }
    size_t column = 0;
    for (size_t i = 0; i < m_fields.size(); i++) {
        const ExportField &field = m_fields[i];
        float value = values[i];
        if (field.info.bits > 0) {
            int bits = isnan(value) ? 0 : (int)value;
            for (int j = 0; j < field.getNumColumns(); j++) {
                m_writer.writeBit((bits >> (field.getFirstBit() + j)) & 1);
            }
        } else {
            m_writer.flushBits();
            m_writer.writeFloat(value);
            if (!isnan(value) && !(field.rangeMin < field.rangeMax)) {
                dlog_file::Range &range = m_parameters->yAxes[column].range;
                range.min = std::min(range.min, value);
                range.max = std::max(range.max, value);
            }
        }
        column += field.getNumColumns();
    }
    m_writer.flushBits();
    m_row++;
}

bool DlogExport::step() {
    m_writer.setBuffer(m_buffer.data(), (uint32_t)m_buffer.size());
    m_writer.reset();
    return (m_readSamples ? stepSamples() : stepGrid()) && flushRows();
}

bool DlogExport::stepGrid() {
    uint32_t count = (uint32_t)std::min((uint64_t)m_stepRows, m_numRows - m_row);
    double from = m_from + m_row * m_period;
    double to = from + count * m_period;

    // the sample at the middle of the first row can start before it
    double readFrom = std::max(floor(from - m_samplePeriods.longest), 0.0);
    double readTo = ceil(to);
    uint32_t maxPoints = m_samplePeriods.isEverySampleNeeded ? UINT32_MAX : (uint32_t)((readTo - readFrom) / MAX_POINT_LENGTH);

    std::vector<std::vector<Record>> rows;
    for (size_t i = 0; i < m_fields.size(); i++) {
        std::vector<DataPoint> data;
        if (!m_readData(i, readFrom, readTo, maxPoints, data)) {
            return false;
        }
        rows.push_back(getRows(data, from, m_period, count, m_fields[i].info.bits > 0));
    }

    std::vector<float> values(m_fields.size());
    for (uint32_t row = 0; row < count; row++) {
        for (size_t i = 0; i < m_fields.size(); i++) {
            const Record &record = rows[i][row];
            values[i] = record.validTime <= 0 ? NAN : m_fields[i].info.bits > 0 ? record.max : record.avg;
        }
        writeRow(values.data());
    }
    return true;
}

bool DlogExport::stepSamples() {
    if (m_readTime >= m_to + m_period) {
        m_rowMaker->process(INFINITY);
        return true;
    }
    double end = std::min(m_readTime + std::max(m_stepRows * m_period, MIN_STEP_TIME), m_to + m_period);
    std::vector<std::vector<Block>> blocks(m_fields.size());
    for (size_t i = 0; i < m_fields.size(); i++) {
        if (!m_readSamples(i, m_readTime, end, blocks[i])) {
            return false;
        }
    }
    if (!m_rowMaker) {
        startRowMaker(blocks);
    }
    for (size_t i = 0; i < m_fields.size(); i++) {
        NextSample &next = m_nextSamples[i];
        for (auto &block : blocks[i]) {
            double step = fabs(block.time - next.time);
            // (at the start of the step it is a part of a chunk)
            bool isNext = block.period == next.period && (step < block.period / 2 || (!block.gap && step <= MAX_TIME_STEP));
            if (!isNext) {
                next.stream++;
                next.reading = 0;
            }
            block.stream = next.stream;
            block.reading = next.reading;
            next.reading += (int64_t)block.values.size();
            next.time = block.end();
            next.period = block.period;
        }
    }

    // In the order of their time, with the rows made in between: the samples of a module with another
    // clock are at the right rows only near the time of their block.
    std::vector<size_t> numAdded(m_fields.size());
    while (true) {
        int first = -1;
        for (size_t i = 0; i < m_fields.size(); i++) {
            if (numAdded[i] < blocks[i].size() && (first == -1 || blocks[i][numAdded[i]].time < blocks[first][numAdded[first]].time)) {
                first = (int)i;
            }
        }
        if (first == -1) {
            break;
        }
        const Block &block = blocks[first][numAdded[first]++];
        m_rowMaker->addReadings(first, block);
        m_rowMaker->process(block.time);
    }
    m_readTime = end;
    // a row that ends before it has all of its samples
    m_rowMaker->process(end + RowMaker::MAX_LATE - END_MARGIN);
    return true;
}

bool DlogExport::finish(const std::vector<Event> &bookmarks) {
    if (m_rowMaker) {
        m_numRows = m_row;
        m_period = m_rowMaker->getPeriod();
        setAxisEnd();
    }
    std::vector<dlog_bookmarks::Bookmark> fileBookmarks;
    for (const auto &bookmark : bookmarks) {
        double row = floor((bookmark.time - m_from) / m_period);
        fileBookmarks.push_back({ (uint32_t)std::clamp(row, 0.0, std::max(m_numRows - 1.0, 0.0)), bookmark.text });
    }
    if (!dlog_bookmarks::write(m_file, fileBookmarks)) {
        return false;
    }

    for (int i = 0; i < m_parameters->numYAxes; i++) {
        dlog_file::Range &range = m_parameters->yAxes[i].range;
        if (range.min > range.max) {
            // no values
            range = { 0, 1 };
        } else if (range.min == range.max) {
            range.max = range.min + 1;
        }
    }
    m_finished = writeHeader((uint32_t)m_numRows, (uint32_t)bookmarks.size()) && m_file.close();
    if (m_finished) {
        onStorageFileChangeHook(m_filePath.c_str());
    }
    return m_finished;
}

} // namespace history
} // namespace eez
