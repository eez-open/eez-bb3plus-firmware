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

// Records the detail of the fields of a rule: makes the samples from the
// readings, keeps the last ones for the time before the condition is true, and
// gives the ones to write. The history thread only. The times are monotonic.

#include <math.h>
#include <stdint.h>

#include <deque>
#include <functional>
#include <vector>

#include <bb3/history/rule.h>

namespace eez {
namespace history {

// Where the stream was at a sync pulse.
struct SyncPoint {
    uint32_t syncSeq;
    // of the pulse, monotonic
    double time;
    // the number of the reading, with the part of it before the pulse
    double reading;
};

// the smallest and the largest reading of a sample, NAN: none
struct SampleRange {
    float min;
    float max;
};

// Consecutive readings of a stream, or samples made from them.
struct Block {
    // of the start of the first one
    double time = 0;
    // UTC = time + utcOffset
    double utcOffset = 0;
    double period = 0;
    // some are missing before it
    bool gap = false;
    std::vector<float> values;
    // of samples, for each of them; empty: they are not known, or the samples are the readings
    std::vector<SampleRange> ranges;

    // Only of readings: the stream, another one after it was restarted, and the number of the first
    // reading in it.
    uint32_t stream = 0;
    int64_t reading = 0;
    // the pulses since the block before it
    std::vector<SyncPoint> syncPoints;

    // Only of samples read from a file: the period by the clock of BB3+.
    double realPeriod = 0;

    double end() const {
        return time + values.size() * period;
    }
};

// The average of readings: of a bit field the AND of them in bits 0 - 7 and the OR in bits
// 8 - 15.
class Average {
public:
    explicit Average(bool bits) : m_bits(bits) {
    }
    // weight: how much of the reading is in the average, e.g. a part of it
    void add(float reading, double weight) {
        if (!isnan(reading)) {
            m_weight += weight;
            m_sum += reading * weight;
            m_range.min = fminf(m_range.min, reading);
            m_range.max = fmaxf(m_range.max, reading);
            if (m_bits) {
                m_and &= (int)reading;
                m_or |= (int)reading;
            }
        }
    }
    const SampleRange &getRange() const {
        return m_range;
    }
    // Returns it, NAN without readings, and starts the next one.
    float take() {
        float value = m_weight <= 0 ? NAN : m_bits ? (float)((m_and & 0xFF) | (m_or & 0xFF) << 8) : (float)(m_sum / m_weight);
        m_weight = 0;
        m_sum = 0;
        m_range = { NAN, NAN };
        m_and = 0xFF;
        m_or = 0;
        return value;
    }

private:
    bool m_bits;
    double m_weight = 0;
    double m_sum = 0;
    SampleRange m_range = { NAN, NAN };
    int m_and = 0xFF;
    int m_or = 0;
};

// Averages the readings to the period. If it isn't a multiple of theirs, a part of a reading
// is in one sample and the rest in the next. The samples are the readings if the period is
// shorter.
class Averager {
public:
    // hasRanges: the samples of more than one reading have their ranges, not of a bit field
    Averager(double period, bool bits, bool hasRanges = false) : m_period(period), m_hasRanges(hasRanges && !bits), m_average(bits) {
    }
    // The samples finished with these readings, false if none. The readings of a
    // sample that isn't complete before a gap are left out.
    bool add(const Block &readings, Block &samples);

private:
    double m_period;
    bool m_hasRanges;
    double m_readingPeriod = 0;
    double m_utcOffset = 0;
    bool m_gap = true;
    // the sample being made: the number of readings in it
    double m_count = 0;
    double m_time = 0;
    Average m_average;
};

class DetailRecorder {
public:
    // The samples to record of the field (an index in Rule::fields). Block::gap also if samples
    // before them were not recorded.
    std::function<void(int field, Block &&samples)> onSamples;
    // The recording started or stopped. time: the start of the first sample or the end of the last
    // one, so the time before and after the condition is a part of it.
    std::function<void(bool started, double time)> onRecording;

    // bits: for each field of the rule, it is a bit field. The condition of the
    // rule has to be right (Condition::parse).
    DetailRecorder(const Rule &rule, const std::vector<bool> &bits, double now);

    const Rule &getRule() const {
        return m_rule;
    }
    const Condition &getCondition() const {
        return m_condition;
    }

    // Readings of a field of the rule.
    void addReadings(int field, const Block &readings);
    // Readings of the field of a term, or a new value of it.
    void addTermReadings(int term, const Block &readings);
    void addTermValue(int term, double time, float value);

    // Gives the samples that are to be recorded.
    void process(double now);
    // Ends the recording now.
    void stop(double now);
    bool isRecording() const {
        return m_recording;
    }

    // The readings and the values of the terms come at most this much after
    // their time.
    static constexpr double MAX_LATE = 1.5;

private:
    struct Field {
        Averager averager;
        std::deque<Block> blocks;
        // The numbers of the blocks from the start: of the next one that comes, and of the
        // one after the last recorded one.
        std::deque<uint64_t> numbers;
        uint64_t nextNumber = 0;
        uint64_t nextRecorded = 0;
    };
    // a term got true or false
    struct Change {
        double time;
        int term;
        bool state;
    };

    Rule m_rule;
    Condition m_condition;
    std::vector<Field> m_fields;
    // there are no samples before it
    double m_start;

    // the last state of each term, and at the time of the processed changes
    std::vector<bool> m_newStates;
    std::vector<bool> m_states;
    std::vector<Change> m_changes;
    bool m_true = false;

    // recorded is what is in [m_from, m_until)
    double m_from = INFINITY;
    double m_until = -INFINITY;
    bool m_recording = false;

    void setTrue(bool value, double time);
    void writeBlocks();
};

} // namespace history
} // namespace eez
