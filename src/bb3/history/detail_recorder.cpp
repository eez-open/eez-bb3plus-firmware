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

#include <bb3/history/detail_recorder.h>

namespace eez {
namespace history {

// the period is a multiple of the one of the readings if it differs by less than this part: the
// periods of the streams are floats
static const double MULTIPLE_TOLERANCE = 1e-4;
// a smaller part of a reading is only a rounding error
static const double MIN_PART = 1e-6;

bool Averager::add(const Block &readings, Block &samples) {
    if (readings.gap || readings.period != m_readingPeriod || readings.utcOffset != m_utcOffset) {
        m_count = 0;
        m_average.take();
        m_gap = true;
    }
    m_readingPeriod = readings.period;
    m_utcOffset = readings.utcOffset;

    // the number of readings in a sample
    double n = std::max(1.0, m_period / readings.period);
    if (fabs(n - round(n)) <= n * MULTIPLE_TOLERANCE) {
        n = round(n);
    }
    samples.utcOffset = readings.utcOffset;
    samples.period = n * readings.period;
    samples.values.clear();
    samples.ranges.clear();
    bool hasRanges = m_hasRanges && n > 1;

    for (size_t i = 0; i < readings.values.size(); i++) {
        // the rest of a reading that ends the sample is in the next one
        for (double rest = 1; rest > MIN_PART;) {
            if (m_count == 0) {
                m_time = readings.time + (i + 1 - rest) * readings.period;
            }
            double part = std::min(rest, n - m_count);
            m_average.add(readings.values[i], part);
            m_count += part;
            rest -= part;
            if (m_count >= n - MIN_PART) {
                if (samples.values.empty()) {
                    samples.time = m_time;
                }
                if (hasRanges) {
                    samples.ranges.push_back(m_average.getRange());
                }
                samples.values.push_back(m_average.take());
                m_count = 0;
            }
        }
    }

    if (samples.values.empty()) {
        return false;
    }
    samples.gap = m_gap;
    m_gap = false;
    return true;
}

////////////////////////////////////////////////////////////////////////////////

DetailRecorder::DetailRecorder(const Rule &rule, const std::vector<bool> &bits, double now) : m_rule(rule), m_start(now) {
    m_condition.parse(rule.condition);
    for (size_t i = 0; i < rule.fields.size(); i++) {
        m_fields.push_back({ Averager(rule.period, bits[i], rule.period >= MIN_RANGE_PERIOD), {}, {} });
    }
    m_newStates.resize(m_condition.getTerms().size());
    m_states = m_newStates;
    // no terms: always
    m_true = m_condition.evaluate(m_states);
    if (m_true) {
        m_from = now - MAX_LATE;
        m_until = INFINITY;
    }
}

void DetailRecorder::addReadings(int field, const Block &readings) {
    Block samples;
    if (m_fields[field].averager.add(readings, samples)) {
        m_fields[field].blocks.push_back(std::move(samples));
        m_fields[field].numbers.push_back(m_fields[field].nextNumber++);
    }
}

void DetailRecorder::addTermReadings(int term, const Block &readings) {
    const Condition::Term &t = m_condition.getTerms()[term];
    bool state = m_newStates[term];
    for (size_t i = 0; i < readings.values.size(); i++) {
        bool newState = t.evaluate(readings.values[i], state);
        if (newState != state) {
            state = newState;
            m_changes.push_back({ readings.time + i * readings.period, term, state });
        }
    }
    m_newStates[term] = state;
}

void DetailRecorder::addTermValue(int term, double time, float value) {
    bool state = m_condition.getTerms()[term].evaluate(value, m_newStates[term]);
    if (state != m_newStates[term]) {
        m_newStates[term] = state;
        m_changes.push_back({ time, term, state });
    }
}

void DetailRecorder::setTrue(bool value, double time) {
    if (value == m_true) {
        return;
    }
    m_true = value;
    if (value) {
        // what the last time still needs, before its range is replaced
        writeBlocks();
        double from = time - m_rule.before;
        if (from > m_until) {
            m_from = from;
        }
        m_from = std::min(m_from, from);
        // the samples until m_until are already recorded
        double start = std::max({ from, m_until, m_start });
        m_until = INFINITY;
        if (!m_recording) {
            m_recording = true;
            onRecording(true, start);
        }
    } else {
        m_until = time + m_rule.after;
    }
}

void DetailRecorder::writeBlocks() {
    for (size_t i = 0; i < m_fields.size(); i++) {
        // the blocks before the range stay: the range can still start earlier
        // for them
        Field &field = m_fields[i];
        size_t first = 0;
        while (first < field.blocks.size() && field.blocks[first].end() <= m_from) {
            first++;
        }
        size_t end = first;
        for (; end < field.blocks.size() && field.blocks[end].time < m_until; end++) {
            Block &block = field.blocks[end];
            block.gap = block.gap || field.numbers[end] != field.nextRecorded;
            field.nextRecorded = field.numbers[end] + 1;
            onSamples((int)i, std::move(block));
        }
        field.blocks.erase(field.blocks.begin() + first, field.blocks.begin() + end);
        field.numbers.erase(field.numbers.begin() + first, field.numbers.begin() + end);
    }
}

void DetailRecorder::process(double now) {
    if (m_true && !m_recording) {
        // no terms
        m_recording = true;
        onRecording(true, now);
    }

    // the terms come from several streams, a change is final when nothing
    // before it can come any more
    std::stable_sort(m_changes.begin(), m_changes.end(), [](const Change &a, const Change &b) { return a.time < b.time; });
    size_t count = 0;
    while (count < m_changes.size() && (m_states.size() == 1 || m_changes[count].time <= now - MAX_LATE)) {
        const Change &change = m_changes[count++];
        m_states[change.term] = change.state;
        setTrue(m_condition.evaluate(m_states), change.time);
    }
    m_changes.erase(m_changes.begin(), m_changes.begin() + count);

    writeBlocks();

    if (m_recording && now - 2 * MAX_LATE > m_until) {
        m_recording = false;
        onRecording(false, m_until);
    }

    // a change that is not here yet can need the time before it
    double keepFrom = now - 2 * MAX_LATE - m_rule.before;
    for (auto &field : m_fields) {
        while (!field.blocks.empty() && field.blocks.front().end() < keepFrom) {
            field.blocks.pop_front();
            field.numbers.pop_front();
        }
    }
}

void DetailRecorder::stop(double now) {
    if (m_recording) {
        writeBlocks();
        m_recording = false;
        onRecording(false, std::min(now, m_until));
    }
}

} // namespace history
} // namespace eez
