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

#include <bb3/history/field_recorder.h>

#include <bb3/history/sample_times.h>
#include <bb3/module/module.h>

namespace eez {
namespace history {

std::atomic<double> g_utcOffset{0};

// The readings come at most this long after they are taken, and never before.
// Outside of it the mapping to the time is wrong, e.g. there were no sync pulses
// for hours.
static const double MAX_LATE = 1.0;
static const double MAX_EARLY = 0.1;

// The real period is measured between two pulses at least this far apart (the time of a pulse is
// exact to about 0.1 ms), and at most: the clock changes with the temperature.
static const double MIN_REFERENCE_TIME = 5;
static const double MAX_REFERENCE_TIME = 60;

// The time of the readings jumps by more than this only after a long time without sync pulses: a new
// block, a block has only the time of its first reading.
static const double MAX_TIME_STEP = 1e-3;

static uint32_t getNextStream() {
    static std::atomic<uint32_t> stream{0};
    return ++stream;
}

FieldRecorder::FieldRecorder(bool bits, bool makeSummary) : m_stream(getNextStream()), m_makeSummary(makeSummary), m_summary(bits) {
}

void FieldRecorder::onFieldSamples(uint32_t seq, const float *values, uint32_t count, float period) {
    double now = getMonotonicTime();
    double utcOffset = g_utcOffset;

    std::lock_guard<std::mutex> lock(m_mutex);

    int64_t reading = extend(seq);
    bool missing = reading != m_nextReading || m_restarted;
    if (missing) {
        m_gap = true;
    }
    bool restarted = m_restarted;
    m_restarted = false;
    if (m_anchored && m_period > 0 && period != m_period) {
        // the module changed its rate from this reading on
        setAnchor((double)reading, timeOf((double)reading));
        m_hasReference = false;
        m_realPeriod = 0;
    }
    bool isPeriodNew = period != m_period;
    m_period = period;
    m_nextReading = reading + count;

    double early = m_anchored ? timeOf((double)m_nextReading) - now : INFINITY;
    if (early > MAX_EARLY || early < -MAX_LATE) {
        setAnchor((double)m_nextReading, now);
        m_isTimeEstimated = true;
    }

    double time = timeOf((double)reading);
    if (isPeriodNew) {
        m_periodTime = time;
    }
    if (m_hasEnd && missing && time > m_end) {
        if (m_missing.time == 0) {
            m_missing.start = m_end;
        }
        m_missing.time += time - m_end;
        m_missing.restarted = m_missing.restarted || restarted;
    }
    m_hasEnd = true;
    m_end = timeOf((double)m_nextReading);

    if (m_keepReadings) {
        keepReadings(reading, time, utcOffset, values, count);
    }
    if (m_makeSummary) {
        m_summary.add(time, utcOffset, period, values, count);
    }
}

void FieldRecorder::keepReadings(int64_t reading, double time, double utcOffset, const float *values, uint32_t count) {
    if (m_numReadings + count > MAX_READINGS) {
        m_dropped = true;
        m_gap = true;
        return;
    }
    if (m_gap || m_isTimeCorrected || m_blocks.empty() || m_blocks.back().period != m_period || m_blocks.back().utcOffset != utcOffset ||
        m_blocks.back().values.size() + count > MAX_BLOCK_READINGS || fabs(time - m_blocks.back().end()) > MAX_TIME_STEP) {
        m_blocks.push_back({ time, utcOffset, m_period, m_gap, {}, m_stream, reading, std::move(m_syncPoints) });
        m_syncPoints.clear();
        m_gap = false;
        m_isTimeCorrected = false;
    }
    m_blocks.back().values.insert(m_blocks.back().values.end(), values, values + count);
    m_numReadings += count;
}

void FieldRecorder::setKeepReadings(bool keep) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (keep != m_keepReadings) {
        m_keepReadings = keep;
        m_blocks.clear();
        m_syncPoints.clear();
        m_numReadings = 0;
        m_gap = true;
    }
}

bool FieldRecorder::takeReadings(std::vector<Block> &blocks) {
    std::lock_guard<std::mutex> lock(m_mutex);
    blocks.swap(m_blocks);
    m_numReadings = 0;
    bool dropped = m_dropped;
    m_dropped = false;
    return !dropped;
}

void FieldRecorder::onFieldSync(uint32_t syncSeq, uint32_t seq, float fraction) {
    double time;
    if (!modules::getSyncPulseTime(syncSeq, time)) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    double reading = (double)extend(seq) + fraction;
    updateRealPeriod(reading, time);
    setAnchor(reading, time);
    if (m_isTimeEstimated) {
        // the readings before it have the estimated time, however small the correction is
        m_isTimeEstimated = false;
        m_isTimeCorrected = true;
    }
    if (isinf(m_syncTime)) {
        m_firstSyncedTime = timeOf((double)m_nextReading);
    }
    m_syncTime = time;
    if (m_keepReadings) {
        m_syncPoints.push_back({ syncSeq, time, reading });
    }
}

void FieldRecorder::updateRealPeriod(double reading, double time) {
    double length = time - m_referenceTime;
    if (m_hasReference && length < MIN_REFERENCE_TIME) {
        return;
    }
    if (m_hasReference) {
        double period = length / (reading - m_referenceReading);
        if (m_period > 0 && fabs(period / m_period - 1) <= MAX_CLOCK_ERROR) {
            m_realPeriod = period;
            if (length < MAX_REFERENCE_TIME) {
                return;
            }
        } else {
            m_realPeriod = 0;
        }
    }
    m_hasReference = true;
    m_referenceReading = reading;
    m_referenceTime = time;
}

void FieldRecorder::onFieldStreamRestarted() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_stream = getNextStream();
    m_syncPoints.clear();
    m_nextReading = 0;
    m_period = 0;
    m_anchored = false;
    m_isTimeEstimated = false;
    m_restarted = true;
    m_gap = true;
    m_syncTime = -INFINITY;
    m_hasReference = false;
    m_realPeriod = 0;
}

void FieldRecorder::onFieldStreamLost() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_lost = true;
}

void FieldRecorder::takeRecords(std::vector<TimedRecord> &records, double now, bool all) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_summary.takeRecords(records, now, all);
}

FieldRecorder::Missing FieldRecorder::takeMissing() {
    std::lock_guard<std::mutex> lock(m_mutex);
    Missing missing = m_missing;
    m_missing = Missing();
    return missing;
}

bool FieldRecorder::isLost() {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_lost;
}

double FieldRecorder::getSyncTime() {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_syncTime;
}

bool FieldRecorder::getReadyTime(double period, bool needsSync, double &time) {
    // the periods of the streams are floats
    const double TOLERANCE = 1e-3;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!(m_period > 0 && m_period <= period * (1 + TOLERANCE)) || (needsSync && isinf(m_syncTime))) {
        return false;
    }
    time = needsSync ? std::max(m_periodTime, m_firstSyncedTime) : m_periodTime;
    return true;
}

bool FieldRecorder::isPeriodKnown() {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_realPeriod > 0;
}

} // namespace history
} // namespace eez
