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

#include <algorithm>

#include <bb3/history/recording_sampler.h>
#include <bb3/history/row_maker.h>
#include <bb3/history/sample_times.h>

namespace eez {
namespace history {

// parts of the period
static const double PERIOD_TOLERANCE = 1e-4;
static const double END_TOLERANCE = 1e-5;

// With fewer readings in a row its value is the one at the middle.
static const double MIN_AVERAGE_RATIO = 1.5;

// The number of readings in a row is measured between two pulses at least this far apart, better as
// soon as it is the second one; at most: the clocks change with the temperature. Seconds.
static const double MIN_FIRST_MEASURE_TIME = 0.5;
static const double MIN_MEASURE_TIME = 5;
static const double MAX_MEASURE_TIME = 60;

// The time of a pulse is exact to about this, seconds.
static const double MAX_SYNC_ERROR = 1e-4;

static const size_t MAX_SYNC_ROWS = 16;

// The readings before it that are kept: the position of a row can change a bit with a pulse.
static const int64_t KEPT_READINGS = 2;
static const int64_t DROP_READINGS = 65536;

RowMaker::RowMaker(const Parameters &parameters) : m_parameters(parameters) {
    for (bool bits : parameters.bits) {
        m_streams.emplace_back();
        m_streams.back().bits = bits;
    }
}

void RowMaker::addReadings(int field, const Block &readings) {
    if (!readings.values.empty()) {
        m_streams[field].blocks.push_back(readings);
    }
}

double RowMaker::getPeriod() const {
    if (m_reference == -1 || m_lastSyncTime - m_firstSyncTime < MIN_MEASURE_TIME) {
        return m_rowPeriod;
    }
    double divisor = m_numSyncs * m_sumRowRow - m_sumRow * m_sumRow;
    return (m_numSyncs * m_sumRowTime - m_sumRow * m_sumTime) / divisor;
}

double RowMaker::getRowOfTime(double time) const {
    return m_reference == -1 ? (time - m_parameters.start) / m_rowPeriod : m_referenceRow + (time - m_referenceTime) / getLastPeriod();
}

double RowMaker::getTimeOfRow(double row) const {
    return m_reference == -1 ? m_parameters.start + row * m_rowPeriod : m_referenceTime + (row - m_referenceRow) * getLastPeriod();
}

////////////////////////////////////////////////////////////////////////////////
// The start and the end

// The reading of the block the recording starts with, or the number of its readings if it is after it.
static size_t getStartReading(const Block &block, double start) {
    double first = ceil((start - block.time) / block.period - 0.5);
    return (size_t)std::clamp(first, 0.0, (double)block.values.size());
}

bool RowMaker::start(double now) {
    int fastest = -1;
    double fastestPeriod = 0;
    for (size_t i = 0; i < m_streams.size(); i++) {
        const auto &blocks = m_streams[i].blocks;
        auto block = std::find_if(blocks.begin(), blocks.end(), [&](const Block &block) {
            return getStartReading(block, m_parameters.start) < block.values.size();
        });
        if (block == blocks.end()) {
            if (now < m_parameters.start + MAX_LATE) {
                return false;
            }
            continue;
        }
        // (a bit field is always at the fastest rate it can have)
        bool isBetter = fastest == -1 || (m_streams[fastest].bits && !m_streams[i].bits) ||
                        (m_streams[fastest].bits == m_streams[i].bits && block->period < fastestPeriod);
        if (isBetter) {
            fastest = (int)i;
            fastestPeriod = block->period;
        }
    }

    double period = m_parameters.period;
    bool isFaster = fastestPeriod < period * (1 - PERIOD_TOLERANCE);
    m_rowPeriod = isFaster ? period : fastestPeriod;
    if (fastest != -1 && !(isFaster && period >= RecordingSampler::MIN_CLOCK_PERIOD)) {
        startReference(fastest);
    }

    double numRows = (m_parameters.end - m_parameters.start) / m_rowPeriod;
    m_isStarted = true;
    m_endRow = INFINITY;
    m_numRows = UINT32_MAX;
    setEnd(numRows);
    return true;
}

// The rows are the readings of the field, the first one is the nearest to the start.
void RowMaker::startReference(int field) {
    m_reference = field;
    Stream &stream = m_streams[field];
    size_t index = 0;
    while (getStartReading(stream.blocks[index], m_parameters.start) == stream.blocks[index].values.size()) {
        index++;
    }
    const Block &block = stream.blocks[index];
    size_t first = getStartReading(block, m_parameters.start);
    m_referenceTime = block.time + first * block.period;
    // (not 0 if it has no readings at the start)
    m_referenceRow = floor((m_referenceTime - m_parameters.start) / m_rowPeriod + 0.5);
    int64_t reading = block.reading + (int64_t)first;

    // the sync points of the blocks before it are needed
    while (index > 0) {
        const Block &previous = stream.blocks[index - 1];
        const Block &next = stream.blocks[index];
        if (previous.stream != next.stream || previous.period != next.period ||
            previous.reading + (int64_t)previous.values.size() != next.reading) {
            break;
        }
        index--;
    }
    stream.blocks.erase(stream.blocks.begin(), stream.blocks.begin() + index);

    const Block &firstBlock = stream.blocks.front();
    stream.id = firstBlock.stream;
    stream.period = firstBlock.period;
    stream.nextReading = firstBlock.reading;
    double ratio = m_rowPeriod / firstBlock.period;
    startSegment(stream, m_referenceRow - (double)(reading - firstBlock.reading) / ratio, firstBlock.reading, ratio);
}

void RowMaker::setEnd(double endRow) {
    m_endRow = std::min(m_endRow, endRow);
    // the end of a stopped recording is in the middle of a row
    double numRows = m_reference == -1 ? ceil(m_endRow - END_TOLERANCE) : floor(m_endRow + 0.5);
    if (m_reference != -1) {
        m_endRow = numRows;
    }
    m_numRows = std::max((uint32_t)std::clamp(numRows, 0.0, (double)UINT32_MAX), m_row);
}

void RowMaker::stop(double time) {
    m_parameters.end = std::min(m_parameters.end, time);
    if (m_isStarted) {
        setEnd(getRowOfTime(time));
    }
}

////////////////////////////////////////////////////////////////////////////////
// The readings

// The next readings of the stream start at the row.
void RowMaker::startSegment(Stream &stream, double row, int64_t reading, double ratio) {
    if (!stream.segments.empty()) {
        stream.segments.back().endPosition = stream.endPosition;
    }
    Segment segment;
    segment.anchorRow = row;
    segment.startPosition = stream.endPosition;
    segment.anchorPosition = (double)stream.endPosition;
    segment.endPosition = INT64_MAX;
    segment.startReading = reading;
    segment.ratio = ratio;
    stream.segments.push_back(segment);
}

void RowMaker::useBlocks(int field) {
    Stream &stream = m_streams[field];
    while (!stream.blocks.empty()) {
        Block block = std::move(stream.blocks.front());
        stream.blocks.pop_front();
        useBlock(field, std::move(block));
    }
}

void RowMaker::useBlock(int field, Block &&block) {
    Stream &stream = m_streams[field];
    bool isReference = field == m_reference;

    if (stream.segments.empty() || block.stream != stream.id) {
        double row = getRowOfTime(block.time);
        if (isReference) {
            row = floor(row + 0.5);
        }
        startSegment(stream, row, block.reading, m_rowPeriod / block.period);
    } else if (block.reading != stream.nextReading || block.period != stream.period) {
        // some are lost, or the module changed its rate
        const Segment &last = stream.segments.back();
        bool isSynced = last.isSynced;
        double ratio = block.period == stream.period ? last.ratio : m_rowPeriod / block.period;
        startSegment(stream, last.getRow((double)(last.startPosition + block.reading - last.startReading)), block.reading, ratio);
        Segment &segment = stream.segments.back();
        segment.isSynced = isSynced;
        segment.measureRow = segment.getStartRow();
        segment.measurePosition = (double)segment.startPosition;
    }
    stream.id = block.stream;
    stream.period = block.period;
    stream.nextReading = block.reading + (int64_t)block.values.size();

    Segment &segment = stream.segments.back();
    auto getPosition = [&](double reading) { return (double)segment.startPosition + (reading - (double)segment.startReading); };
    double blockPosition = getPosition((double)block.reading);
    if (isReference) {
        m_referenceTime = block.time;
        m_referenceRow = segment.getRow(blockPosition);
        m_referenceEnd = block.end();
        if (m_parameters.isBlockTimeExact) {
            m_referenceClock = block.realPeriod / block.period;
            addReferenceSync({ 0, block.time, blockPosition });
        }
    } else if (m_parameters.isBlockTimeExact) {
        setBlockAnchor(field, block, blockPosition);
    } else if (!segment.isSynced) {
        segment.anchorRow = getRowOfTime(block.time);
        segment.anchorPosition = blockPosition;
    }

    stream.values.insert(stream.values.end(), block.values.begin(), block.values.end());
    stream.endPosition += (int64_t)block.values.size();

    for (const auto &point : block.syncPoints) {
        SyncPosition sync = { point.syncSeq, point.time, getPosition(point.reading) };
        if (!isReference) {
            stream.syncPositions.push_back(sync);
        } else if (sync.position >= (double)segment.startPosition - 1) {
            addReferenceSync(sync);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// The sync pulses

void RowMaker::addReferenceSync(const SyncPosition &sync) {
    double row = m_streams[m_reference].segments.back().getRow(sync.position);
    m_syncRows.push_back({ sync.syncSeq, row });
    if (m_syncRows.size() > MAX_SYNC_ROWS) {
        m_syncRows.pop_front();
    }

    if (m_numSyncs == 0) {
        m_firstSyncTime = sync.time;
        m_firstSyncRow = row;
    }
    m_lastSyncTime = sync.time;
    double x = row - m_firstSyncRow;
    double y = sync.time - m_firstSyncTime;
    m_numSyncs++;
    m_sumRow += x;
    m_sumTime += y;
    m_sumRowRow += x * x;
    m_sumRowTime += x * y;
}

// The pulses the row is known of now correct the positions of the stream.
void RowMaker::useSyncPositions(int field, double now) {
    Stream &stream = m_streams[field];
    size_t numUsed = 0;
    for (size_t i = 0; i < stream.syncPositions.size(); i++) {
        const SyncPosition &sync = stream.syncPositions[i];
        double row;
        auto syncRow = std::find_if(m_syncRows.begin(), m_syncRows.end(), [&](const SyncRow &r) { return r.syncSeq == sync.syncSeq; });
        if (m_reference == -1 || (syncRow == m_syncRows.end() && now > m_referenceEnd + MAX_LATE)) {
            row = getRowOfTime(sync.time);
        } else if (syncRow != m_syncRows.end()) {
            row = syncRow->row;
        } else {
            continue;
        }
        setAnchor(stream, row, sync.position);
        numUsed = i + 1;
    }
    stream.syncPositions.erase(stream.syncPositions.begin(), stream.syncPositions.begin() + numUsed);
    if (stream.syncPositions.size() > MAX_SYNC_ROWS) {
        stream.syncPositions.erase(stream.syncPositions.begin());
    }
}

void RowMaker::setAnchor(Stream &stream, double row, double position) {
    Segment &segment = stream.segments.back();
    if (position < (double)segment.startPosition - 1) {
        // of the readings before it
        return;
    }
    segment.anchorRow = row;
    segment.anchorPosition = position;
    double time = (row - segment.measureRow) * m_rowPeriod;
    if (!segment.isSynced) {
        segment.isSynced = true;
    } else if (time < (segment.isRatioMeasured ? MIN_MEASURE_TIME : MIN_FIRST_MEASURE_TIME)) {
        return;
    } else {
        double ratio = (position - segment.measurePosition) / (row - segment.measureRow);
        if (fabs(ratio * stream.period / m_rowPeriod - 1) <= MAX_CLOCK_ERROR) {
            segment.ratio = ratio;
            segment.isRatioMeasured = segment.isRatioMeasured || time >= MIN_MEASURE_TIME;
        }
        if (time < MAX_MEASURE_TIME) {
            return;
        }
    }
    segment.measureRow = row;
    segment.measurePosition = position;
}

// isBlockTimeExact: the block starts at the position.
void RowMaker::setBlockAnchor(int field, const Block &block, double position) {
    Segment &segment = m_streams[field].segments.back();
    double row = getRowOfTime(block.time);
    const auto &modules = m_parameters.modules;
    if (m_reference != -1 && !modules.empty() && modules[field] == modules[m_reference]) {
        // The two have the same clock: a small difference is only the error of the times.
        bool isPlaced = segment.isSynced && fabs(segment.getRow(position) - row) * m_rowPeriod <= MAX_SYNC_ERROR;
        segment.isSynced = true;
        if (isPlaced) {
            return;
        }
    } else {
        segment.ratio = m_rowPeriod * m_referenceClock / block.realPeriod;
    }
    segment.anchorRow = row;
    segment.anchorPosition = position;
}

////////////////////////////////////////////////////////////////////////////////
// The rows

// Adds the readings from nextPosition up to end that are in the row, from and to are the positions of its
// start and end.
void RowMaker::addToValue(Stream &stream, const Segment &segment, double from, double to, int64_t end) {
    end = std::min({ end, stream.endPosition, segment.endPosition });
    for (int64_t i = std::max(stream.nextPosition, stream.firstPosition); i < end; i++) {
        float reading = stream.values[(size_t)(i - stream.firstPosition)];
        if (isnan(reading)) {
            continue;
        }
        if (stream.bits) {
            // once, in the row with its middle
            if (i + 0.5 >= from && i + 0.5 < to) {
                stream.orBits |= (int)reading;
                stream.weight = 1;
            }
            continue;
        }
        double weight = std::min(to, (double)(i + 1)) - std::max(from, (double)i);
        if (weight > 0) {
            stream.sum += reading * weight;
            stream.weight += weight;
        }
    }
    stream.nextPosition = std::max(stream.nextPosition, end);
}

void RowMaker::finishValue(Stream &stream) {
    if (stream.weight > 0) {
        stream.value = stream.bits ? (float)stream.orBits : (float)(stream.sum / stream.weight);
    }
    stream.isRowDone = true;
}

// The value of the row m_row. False if it needs readings that are not here yet.
bool RowMaker::makeValue(Stream &stream, bool isForced) {
    if (stream.isRowDone) {
        return true;
    }
    if (!stream.isRowStarted) {
        stream.isRowStarted = true;
        stream.nextPosition = INT64_MIN;
        stream.sum = stream.weight = 0;
        stream.orBits = 0;
        stream.value = NAN;
    }

    double rowEnd = std::min(m_row + 1.0, m_endRow);
    while (!stream.segments.empty()) {
        const Segment &segment = stream.segments.front();
        bool hasNext = stream.segments.size() > 1;
        double from = segment.getPosition(m_row);
        double to = segment.getPosition(rowEnd);

        if (segment.ratio <= MIN_AVERAGE_RATIO) {
            if (hasNext && stream.segments[1].getStartRow() <= m_row + 0.5) {
                stream.segments.pop_front();
                continue;
            }
            int64_t middle = (int64_t)floor(segment.getPosition(m_row + 0.5) + END_TOLERANCE);
            if (middle >= stream.endPosition && !hasNext && !isForced) {
                return false;
            }
            if (stream.weight == 0 && middle >= stream.firstPosition && middle >= segment.startPosition &&
                middle < std::min(stream.endPosition, segment.endPosition)) {
                stream.value = stream.values[(size_t)(middle - stream.firstPosition)];
            }
            finishValue(stream);
            return true;
        }

        if (stream.nextPosition < segment.startPosition) {
            stream.nextPosition = std::max((int64_t)floor(from), segment.startPosition);
        }
        int64_t end = (int64_t)ceil(to - END_TOLERANCE);
        bool isComplete = hasNext || end <= stream.endPosition;
        // the last ones only when the end of the row can't change any more
        addToValue(stream, segment, from, to, isComplete || isForced ? end : end - KEPT_READINGS);
        if (hasNext && stream.segments[1].getStartRow() < rowEnd) {
            stream.segments.pop_front();
            continue;
        }
        if (!isComplete && !isForced) {
            return false;
        }
        finishValue(stream);
        return true;
    }

    stream.isRowDone = isForced;
    return isForced;
}

// The readings before the next row.
void RowMaker::dropValues(Stream &stream) {
    if (stream.segments.empty()) {
        return;
    }
    double position = std::floor(stream.segments.front().getPosition(m_row)) - KEPT_READINGS;
    if (stream.isRowStarted && stream.nextPosition > INT64_MIN) {
        // (a row can be long)
        position = std::max(position, (double)(stream.nextPosition - KEPT_READINGS));
    }
    int64_t count = (int64_t)std::min(position, (double)stream.endPosition) - stream.firstPosition;
    if (count >= DROP_READINGS && count >= (int64_t)stream.values.size() / 2) {
        stream.values.erase(stream.values.begin(), stream.values.begin() + (size_t)count);
        stream.firstPosition += count;
    }
}

void RowMaker::process(double now) {
    if (isFinished() || (!m_isStarted && !start(now))) {
        return;
    }

    if (m_reference != -1) {
        useBlocks(m_reference);
    }
    double lastRow = m_reference == -1 ? 0 : m_streams[m_reference].segments.back().getRow((double)m_streams[m_reference].endPosition);
    for (size_t i = 0; i < m_streams.size(); i++) {
        if ((int)i != m_reference) {
            useBlocks((int)i);
            if (!m_streams[i].segments.empty()) {
                useSyncPositions((int)i, now);
                lastRow = std::max(lastRow, m_streams[i].segments.back().getRow((double)m_streams[i].endPosition));
            }
        }
    }
    if (isinf(now)) {
        setEnd(lastRow);
    }

    std::vector<float> values(m_streams.size());
    while (m_row < m_numRows) {
        bool isForced = now > getTimeOfRow(std::min(m_row + 1.0, m_endRow)) + MAX_LATE;
        bool isReady = true;
        for (size_t i = 0; i < m_streams.size(); i++) {
            // all of them: a long row takes its readings as they come
            isReady = makeValue(m_streams[i], isForced) && isReady;
            values[i] = m_streams[i].value;
        }
        if (!isReady) {
            break;
        }
        for (auto &stream : m_streams) {
            stream.isRowStarted = stream.isRowDone = false;
        }
        m_row++;
        onRow(values.data());
    }
    for (auto &stream : m_streams) {
        dropValues(stream);
    }
}

} // namespace history
} // namespace eez
