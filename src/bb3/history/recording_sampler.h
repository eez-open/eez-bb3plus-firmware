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

/* Makes the samples of a recording from the readings of its fields.

Until the recording starts the readings are kept, for the time before the trigger. The
samples start exactly at the start of the recording:

    - A period of at least MIN_CLOCK_PERIOD: the samples of all the fields are at the same
      times, start + i * period on the clock of BB3+, whatever clock the module has.
    - A shorter one: the time of a single reading isn't known well enough for that. A sample is
      made of a fixed number of readings, so it has the period of the clock of the module.
    - Readings that are not faster than the period are the samples.

The history thread only. The times are monotonic, seconds. */

#include <math.h>
#include <stdint.h>

#include <deque>
#include <functional>
#include <memory>
#include <vector>

#include <bb3/history/detail_recorder.h>
#include <bb3/history/row_maker.h>

namespace eez {
namespace history {

// Averages the readings to samples at start + i * period, the readings are shorter. A sample
// without a single reading is missing (Block::gap).
class ClockAverager {
public:
    ClockAverager(double start, double period, bool bits) : m_start(start), m_period(period), m_average(bits) {
    }
    void add(const Block &readings);
    // Moves the finished samples to the end of samples, also the ones that end before until:
    // nothing more comes for them.
    void take(double until, std::vector<Block> &samples);

private:
    double m_start;
    double m_period;
    // the sample being made, and if it has readings
    int64_t m_index = 0;
    bool m_hasReadings = false;
    Average m_average;
    // the sample after the last finished one
    int64_t m_next = 0;
    std::vector<Block> m_samples;

    double getTime(int64_t index) const {
        return m_start + index * m_period;
    }
    void finishSample();
};

class RecordingSampler {
public:
    static constexpr double MIN_CLOCK_PERIOD = 0.005;
    // The readings come at most this much after their time.
    static constexpr double MAX_LATE = 1.5;
    // the fields that are not ready after this time are not waited for
    static constexpr double START_TIMEOUT = 3;

    struct Parameters {
        double period = 0;
        // the time before the trigger
        double before = 0;
        // the time after it
        double duration = 0;
        // it starts at once, without a trigger
        bool isImmediate = true;
        // for each field, it is a bit field
        std::vector<bool> bits;
        // the rows of a DLOG file are made too
        bool hasRows = false;
    };

    // Samples of the field, Block::gap if some are missing before them.
    std::function<void(int field, Block &&samples)> onSamples;
    // RowMaker::onRow
    std::function<void(const float *values)> onRow;

    RecordingSampler(const Parameters &parameters, double now);

    // The readings of the field from the time on are as fast as they can be, and their time is
    // right. The recording starts with the first ones all the fields have.
    void setReady(int field, double time);
    bool isReady(int field) const {
        return !isinf(m_fields[field].readyTime);
    }

    void addReadings(int field, const Block &readings);

    // Ignored if there was one.
    void trigger(double time);
    // It ends at the time, or without samples if it has not started.
    void stop(double time);

    // Starts it if the fields are ready and it was triggered, process does it too.
    void start(double now);
    // Gives the samples.
    void process(double now);

    bool isStarted() const {
        return m_isStarted;
    }
    // All the samples and the rows were given.
    bool isFinished() const {
        return m_isFinished;
    }

    // once it is started
    double getStart() const {
        return m_start;
    }
    double getTriggerTime() const {
        return m_triggerTime;
    }
    // it can be earlier than its duration says: stop
    double getEnd() const {
        return m_end;
    }
    // only with rows
    const RowMaker &getRowMaker() const {
        return *m_rowMaker;
    }

private:
    struct Field {
        bool bits;
        double readyTime = INFINITY;
        // not used yet
        std::deque<Block> readings;
        // the end of the last one, and the longest period of them
        double end = -INFINITY;
        double period = 0;
        ClockAverager clockAverager;
        Averager averager;
        // the last samples were not made by the clock averager
        bool isOwnClock = false;
    };

    Parameters m_parameters;
    std::vector<Field> m_fields;
    double m_startTime;
    double m_triggerTime = NAN;
    double m_stopTime = INFINITY;
    bool m_isStarted = false;
    bool m_isFinished = false;
    double m_start = 0;
    double m_end = INFINITY;
    std::unique_ptr<RowMaker> m_rowMaker;

    void addToSamples(int field, Block &&readings);
    void giveSamples(int field, Block &&samples);
};

} // namespace history
} // namespace eez
