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

// Makes the 1 s summary records of a field from all the readings of its stream
// (a follower, FieldStreams::addFollower), and keeps the readings for the
// detail.

#include <atomic>
#include <mutex>
#include <vector>

#include <bb3/history/detail_recorder.h>
#include <bb3/history/summary_maker.h>
#include <bb3/module/module-field-stream.h>

namespace eez {
namespace history {

// The monotonic clock of the sync pulses (modules::getSyncPulseTime), seconds
// (history.cpp).
double getMonotonicTime();
// UTC (seconds since 1970) = the monotonic time + the offset. Changed by the
// history thread when the clock is changed.
extern std::atomic<double> g_utcOffset;

class FieldRecorder : public modules::FieldStreamSink {
public:
    // makeSummary false: it only keeps the readings, for a live analysis
    explicit FieldRecorder(bool bits, bool makeSummary = true);

    // The control thread. The time of a reading comes from the newest sync pulse
    // (the module has its own clock) and the real period between the pulses, or the
    // period of the stream until it is known. Before the first pulse, or if none
    // came for long, from the time the readings came.
    void onFieldSamples(uint32_t seq, const float *values, uint32_t count, float period) override;
    void onFieldSync(uint32_t syncSeq, uint32_t seq, float fraction) override;
    void onFieldStreamLost() override;
    void onFieldStreamRestarted() override;

    // The history thread: moves the finished records to the end of records,
    // see SummaryMaker::takeRecords, now is the monotonic time
    void takeRecords(std::vector<TimedRecord> &records, double now, bool all = false);
    // Keeps the readings from now on, or not.
    void setKeepReadings(bool keep);
    // Moves the kept readings to blocks (empty before). False if some were
    // dropped: the history thread didn't take them for too long.
    bool takeReadings(std::vector<Block> &blocks);
    // the module was reloaded, the recorder is no longer a follower
    bool isLost();
    // the monotonic time of the last sync pulse, -INFINITY if none in the stream
    double getSyncTime();
    // The time from which on the readings are at most the period long and their time comes from the
    // sync pulses (needsSync), false if they are not yet.
    bool getReadyTime(double period, bool needsSync, double &time);
    // The real period is known: there were pulses with enough time between them.
    bool isPeriodKnown();

    // The readings that didn't come since the last call: lost on the way from the
    // module, or while the stream was restarted.
    struct Missing {
        double start = 0; // of the first ones, monotonic
        double time = 0; // seconds, all of them
        bool restarted = false;
    };
    Missing takeMissing();

private:
    // 16 MB, 30 s of the fastest stream
    static const size_t MAX_READINGS = 4 * 1024 * 1024;
    static const size_t MAX_BLOCK_READINGS = 16384;

    std::mutex m_mutex;
    bool m_lost = false;

    // Block::stream
    uint32_t m_stream;

    // the number of the next reading in the stream, 64 bits (the sequence
    // numbers of the stream wrap around), negative if the first one was big
    int64_t m_nextReading = 0;
    float m_period = 0;
    // the reading m_anchorReading is at the time m_anchorTime (monotonic)
    bool m_anchored = false;
    double m_anchorReading = 0;
    double m_anchorTime = 0;
    double m_syncTime = -INFINITY;
    // the anchor is from the time the readings came
    bool m_isTimeEstimated = false;
    // a pulse corrected it, the next readings start a new block
    bool m_isTimeCorrected = false;
    // of the first reading after the first pulse in the stream, and of the first one with the period
    double m_firstSyncedTime = 0;
    double m_periodTime = 0;
    // an older sync pulse, the real period is measured from it
    bool m_hasReference = false;
    double m_referenceReading = 0;
    double m_referenceTime = 0;
    // seconds, 0: not known
    double m_realPeriod = 0;
    bool m_restarted = false;

    // the end of the last reading (monotonic)
    bool m_hasEnd = false;
    double m_end = 0;
    Missing m_missing;

    const bool m_makeSummary;
    SummaryMaker m_summary;

    bool m_keepReadings = false;
    std::vector<Block> m_blocks;
    size_t m_numReadings = 0;
    // some readings before the next one are missing
    bool m_gap = true;
    bool m_dropped = false;
    // since the last block
    std::vector<SyncPoint> m_syncPoints;

    void keepReadings(int64_t reading, double time, double utcOffset, const float *values, uint32_t count);

    int64_t extend(uint32_t seq) const {
        return m_nextReading + (int32_t)(seq - (uint32_t)m_nextReading);
    }
    double timeOf(double reading) const {
        return m_anchorTime + (reading - m_anchorReading) * (m_realPeriod > 0 ? m_realPeriod : m_period);
    }
    void updateRealPeriod(double reading, double time);
    void setAnchor(double reading, double time) {
        m_anchored = true;
        m_anchorReading = reading;
        m_anchorTime = time;
    }
};

} // namespace history
} // namespace eez
