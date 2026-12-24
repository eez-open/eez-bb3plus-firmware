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

namespace eez {
namespace history {

// parts of the period: a reading as long as the sample, and one that ends with it
static const double PERIOD_TOLERANCE = 1e-4;
static const double END_TOLERANCE = 1e-5;

void ClockAverager::finishSample() {
    if (m_hasReadings) {
        float value = m_average.take();
        bool gap = m_index != m_next || m_next == 0;
        if (gap || m_samples.empty()) {
            Block block;
            block.time = getTime(m_index);
            block.period = m_period;
            block.gap = gap;
            m_samples.push_back(block);
        }
        m_samples.back().values.push_back(value);
        m_next = m_index + 1;
        m_hasReadings = false;
    }
    m_index++;
}

void ClockAverager::add(const Block &readings) {
    double tolerance = m_period * END_TOLERANCE;
    for (size_t i = 0; i < readings.values.size(); i++) {
        double from = readings.time + i * readings.period;
        double to = from + readings.period;
        if (from >= getTime(m_index + 1)) {
            finishSample();
            m_index = std::max(m_index, (int64_t)floor((from - m_start) / m_period));
        }
        // (the time of a reading can be corrected back, to a finished sample)
        from = std::max(from, getTime(m_index));
        while (to - from > tolerance) {
            double end = getTime(m_index + 1);
            m_average.add(readings.values[i], std::min(to, end) - from);
            m_hasReadings = true;
            if (to < end - tolerance) {
                break;
            }
            finishSample();
            from = end;
        }
    }
}

void ClockAverager::take(double until, std::vector<Block> &samples) {
    if (m_hasReadings && getTime(m_index + 1) <= until) {
        finishSample();
    }
    for (auto &block : m_samples) {
        samples.push_back(std::move(block));
    }
    m_samples.clear();
}

////////////////////////////////////////////////////////////////////////////////

RecordingSampler::RecordingSampler(const Parameters &parameters, double now) : m_parameters(parameters), m_startTime(now) {
    for (bool bits : parameters.bits) {
        m_fields.push_back({ bits, INFINITY, {}, -INFINITY, 0, ClockAverager(0, parameters.period, bits), Averager(parameters.period, bits) });
    }
}

void RecordingSampler::setReady(int field, double time) {
    m_fields[field].readyTime = time;
}

void RecordingSampler::addReadings(int field, const Block &readings) {
    Field &f = m_fields[field];
    if (!m_isStarted && !f.readings.empty() && !readings.gap) {
        // the first sync pulse can correct the time back: the readings before it are of a wrong time
        Block &last = f.readings.back();
        double count = std::max(floor((readings.time - last.time) / last.period + 0.5), 0.0);
        if (count < (double)last.values.size()) {
            last.values.resize((size_t)count);
        }
    }
    f.readings.push_back(readings);
    // the time of the recording doesn't change with the clock of BB3+
    f.readings.back().utcOffset = 0;
    f.end = readings.end();
    f.period = std::max(m_isStarted ? f.period : 0, readings.period);
}

void RecordingSampler::trigger(double time) {
    if (isnan(m_triggerTime)) {
        m_triggerTime = time;
    }
}

void RecordingSampler::stop(double time) {
    m_stopTime = std::min(m_stopTime, time);
    m_end = std::min(m_end, m_stopTime);
    if (m_rowMaker) {
        m_rowMaker->stop(time);
    }
}

void RecordingSampler::start(double now) {
    if (m_isStarted || m_isFinished || !(m_parameters.isImmediate || !isnan(m_triggerTime))) {
        return;
    }
    double ready = m_startTime;
    bool isTimeout = now - m_startTime > START_TIMEOUT;
    for (const auto &field : m_fields) {
        if (!isTimeout && (isinf(field.readyTime) || field.readings.empty())) {
            return;
        }
        if (!isinf(field.readyTime)) {
            ready = std::max(ready, field.readyTime);
        }
        if (!field.readings.empty()) {
            // (the first one it got can be a little after INITiate:DLOG)
            ready = std::max(ready, field.readings.front().time);
        }
    }

    if (m_parameters.isImmediate) {
        m_start = m_triggerTime = ready;
    } else {
        m_start = std::max(m_triggerTime - m_parameters.before, ready);
    }
    m_end = std::min(std::max(m_triggerTime, m_start) + m_parameters.duration, m_stopTime);
    m_isStarted = true;

    for (auto &field : m_fields) {
        field.clockAverager = ClockAverager(m_start, m_parameters.period, field.bits);
        field.period = 0;
        for (const auto &readings : field.readings) {
            field.period = std::max(field.period, readings.period);
        }
    }

    if (m_parameters.hasRows) {
        RowMaker::Parameters parameters;
        parameters.period = m_parameters.period;
        parameters.start = m_start;
        parameters.end = m_end;
        parameters.bits = m_parameters.bits;
        m_rowMaker = std::make_unique<RowMaker>(parameters);
        m_rowMaker->onRow = [this](const float *values) { onRow(values); };
    }
}

// The readings that are not before the start.
static bool cutStart(Block &readings, double start, double period) {
    // the first one is the nearest to the start, or the one that goes on at the start if the
    // readings are slower than the samples
    double part = readings.period > period * (1 + PERIOD_TOLERANCE) ? 1 - END_TOLERANCE : 0.5;
    double first = ceil((start - readings.time) / readings.period - part);
    if (first >= (double)readings.values.size()) {
        return false;
    }
    if (first > 0) {
        readings.values.erase(readings.values.begin(), readings.values.begin() + (size_t)first);
        readings.time += first * readings.period;
        readings.gap = true;
    }
    return true;
}

void RecordingSampler::giveSamples(int field, Block &&samples) {
    // the last one starts at the end minus the period
    double count = ceil((m_end - samples.time) / samples.period - 0.5);
    if (count < (double)samples.values.size()) {
        samples.values.resize((size_t)std::max(count, 0.0));
    }
    if (!samples.values.empty()) {
        onSamples(field, std::move(samples));
    }
}

void RecordingSampler::addToSamples(int field, Block &&readings) {
    Field &f = m_fields[field];
    double period = m_parameters.period;
    bool isOwnClock = period < MIN_CLOCK_PERIOD || readings.period >= period * (1 - PERIOD_TOLERANCE);
    if (!isOwnClock) {
        // (the end of a stopped recording is in the middle of a sample)
        double count = ceil((m_end - readings.time) / readings.period - END_TOLERANCE);
        if (count < (double)readings.values.size()) {
            readings.values.resize((size_t)std::max(count, 0.0));
        }
        f.clockAverager.add(readings);
        f.isOwnClock = false;
        return;
    }
    if (!cutStart(readings, m_start, period)) {
        return;
    }
    if (!f.isOwnClock) {
        // the module changed its rate
        std::vector<Block> blocks;
        f.clockAverager.take(INFINITY, blocks);
        for (auto &block : blocks) {
            giveSamples(field, std::move(block));
        }
        readings.gap = true;
        f.isOwnClock = true;
    }
    Block samples;
    if (f.averager.add(readings, samples)) {
        giveSamples(field, std::move(samples));
    }
}

void RecordingSampler::process(double now) {
    if (m_isFinished) {
        return;
    }
    start(now);
    if (!m_isStarted) {
        if (!isinf(m_stopTime)) {
            m_isFinished = true;
        }
        // a trigger that is not here yet can need the time before it
        double keepFrom = now - 2 * MAX_LATE - m_parameters.before;
        for (auto &field : m_fields) {
            while (!field.readings.empty() && field.readings.front().end() < keepFrom) {
                field.readings.pop_front();
            }
        }
        return;
    }

    m_isFinished = true;
    for (size_t i = 0; i < m_fields.size(); i++) {
        Field &field = m_fields[i];
        while (!field.readings.empty()) {
            Block readings = std::move(field.readings.front());
            field.readings.pop_front();
            if (m_rowMaker) {
                m_rowMaker->addReadings((int)i, readings);
            }
            if (readings.end() > m_start && readings.time < m_end) {
                addToSamples((int)i, std::move(readings));
            }
        }

        double tolerance = std::max(field.period, m_parameters.period) * END_TOLERANCE;
        bool isFieldFinished = field.end >= m_end - tolerance || now > m_end + MAX_LATE + field.period;
        std::vector<Block> blocks;
        // (a stopped recording ends in the middle of a sample)
        field.clockAverager.take(isFieldFinished ? INFINITY : now - MAX_LATE, blocks);
        for (auto &block : blocks) {
            giveSamples((int)i, std::move(block));
        }
        m_isFinished = m_isFinished && isFieldFinished;
    }
    if (m_rowMaker) {
        m_rowMaker->process(now);
        m_isFinished = m_isFinished && m_rowMaker->isFinished();
    }
}

} // namespace history
} // namespace eez
