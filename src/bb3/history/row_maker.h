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

/* Makes the rows of a DLOG file from the readings of the fields of a recording, while it runs.

A field has its own readings, on the clock of its module. A row has a value of each field, and one
time for all of them:

    - The readings of the fastest field are the rows if they are not faster than the period: none
      is left out or repeated. With a period shorter than RecordingSampler::MIN_CLOCK_PERIOD a row
      is a fixed number of its readings.
    - Otherwise the rows are at exact times, start + i * period on the clock of BB3+.

A value is the average of the readings in the row, or the reading at the middle of the row if it has
only about one. A bit is 1 if it was 1 in a reading of the row.

The readings of the other fields are matched by the sync pulses, which all the modules see at the same
moment. The history thread only. The times are monotonic, seconds. */

#include <math.h>
#include <stdint.h>

#include <deque>
#include <functional>
#include <vector>

#include <bb3/history/detail_recorder.h>

namespace eez {
namespace history {

class RowMaker {
public:
    // The readings come at most this much after their time, a row doesn't wait longer for a field.
    static constexpr double MAX_LATE = 1.5;

    struct Parameters {
        double period = 0;
        double start = 0;
        double end = 0;
        // for each field, it is a bit field
        std::vector<bool> bits;
        // The readings have no sync points: the time and the real period of each block are exact.
        bool isBlockTimeExact = false;
        // For each field, only with isBlockTimeExact: the fields of a module have the same number, their
        // samples stay together. Empty: all are of other modules.
        std::vector<int64_t> modules;
    };

    // A value for each field, NAN: it has no readings in the row. Of a bit field all its bits.
    std::function<void(const float *values)> onRow;

    explicit RowMaker(const Parameters &parameters);

    // The readings in the order of their time, also the ones before the start: their sync points are
    // needed.
    void addReadings(int field, const Block &readings);
    // It ends at the time.
    void stop(double time);
    // Makes the rows that have all of their readings, or don't wait for them any longer. now INFINITY:
    // no more readings come.
    void process(double now);

    // All the rows were made.
    bool isFinished() const {
        return m_isStarted && m_row >= m_numRows;
    }
    uint32_t getNumRows() const {
        return m_row;
    }
    // Of the rows: the measured one if they are the readings of a field and it is known already.
    double getPeriod() const;

private:
    // Consecutive readings of a stream with the same period. The positions are the indexes of the
    // readings in all of the stream, so the ones of the next segment go on.
    struct Segment {
        int64_t startPosition;
        // the one after the last reading, once there is a next segment
        int64_t endPosition;
        // of the reading at startPosition in its stream
        int64_t startReading;
        // position = anchorPosition + (row - anchorRow) * ratio
        double anchorRow;
        double anchorPosition;
        double ratio;
        // The ratio is measured from here.
        double measureRow = 0;
        double measurePosition = 0;
        bool isRatioMeasured = false;
        // the anchor is from a sync pulse
        bool isSynced = false;

        double getPosition(double row) const {
            return anchorPosition + (row - anchorRow) * ratio;
        }
        double getRow(double position) const {
            return anchorRow + (position - anchorPosition) / ratio;
        }
        // (it moves when the time of the readings is corrected by the first pulse)
        double getStartRow() const {
            return getRow((double)startPosition);
        }
    };
    struct SyncPosition {
        uint32_t syncSeq;
        double time;
        double position;
    };
    struct Stream {
        bool bits;
        // not used yet
        std::deque<Block> blocks;

        std::deque<Segment> segments;
        uint32_t id = 0;
        double period = 0;
        int64_t nextReading = 0;
        // the values from the position firstPosition to endPosition
        std::vector<float> values;
        int64_t firstPosition = 0;
        int64_t endPosition = 0;
        // the pulses the row is not known of yet
        std::vector<SyncPosition> syncPositions;

        // the row being made
        bool isRowStarted = false;
        bool isRowDone = false;
        int64_t nextPosition = 0;
        double sum = 0;
        double weight = 0;
        int orBits = 0;
        float value = NAN;
    };
    struct SyncRow {
        uint32_t syncSeq;
        double row;
    };

    Parameters m_parameters;
    std::vector<Stream> m_streams;
    bool m_isStarted = false;
    // the stream the rows are the readings of, -1: the clock of BB3+
    int m_reference = -1;
    double m_rowPeriod = 0;
    uint32_t m_row = 0;
    uint32_t m_numRows = 0;
    // the end in the last row
    double m_endRow = 0;

    // of the reference: the row at the last pulses, and at a time
    std::deque<SyncRow> m_syncRows;
    double m_referenceTime = 0;
    double m_referenceRow = 0;
    double m_referenceEnd = -INFINITY;
    // isBlockTimeExact: the real period of its last block, in periods
    double m_referenceClock = 1;
    // The measured period: the line through the rows and the times of its pulses.
    double m_firstSyncTime = 0;
    double m_lastSyncTime = 0;
    double m_firstSyncRow = 0;
    double m_numSyncs = 0;
    double m_sumRow = 0;
    double m_sumTime = 0;
    double m_sumRowRow = 0;
    double m_sumRowTime = 0;

    bool start(double now);
    void startReference(int field);
    void setEnd(double endRow);
    // the real one of the last rows
    double getLastPeriod() const {
        return m_parameters.isBlockTimeExact ? m_rowPeriod * m_referenceClock : getPeriod();
    }
    double getRowOfTime(double time) const;
    double getTimeOfRow(double row) const;

    void useBlocks(int field);
    void useBlock(int field, Block &&block);
    void startSegment(Stream &stream, double row, int64_t reading, double ratio);
    void addReferenceSync(const SyncPosition &sync);
    void useSyncPositions(int field, double now);
    void setAnchor(Stream &stream, double row, double position);
    void setBlockAnchor(int field, const Block &block, double position);

    bool makeValue(Stream &stream, bool isForced);
    void addToValue(Stream &stream, const Segment &segment, double from, double to, int64_t end);
    void finishValue(Stream &stream);
    void dropValues(Stream &stream);
};

} // namespace history
} // namespace eez
