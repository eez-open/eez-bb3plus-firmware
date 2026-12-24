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
#include <bb3/analysis/live_samples.h>

#include <math.h>

#include <algorithm>

namespace eez {
namespace analysis {

// The end is moved back to a rise by at most this part of the samples.
static const double MAX_MOVED_PART = 0.25;
// how far from the middle a signal must be before and after a rise, a part of its range
static const double RISE_HYSTERESIS = 0.2;

void LiveSamples::clear() {
    m_values.clear();
    m_firstPosition = 0;
    m_times.clear();
}

void LiveSamples::add(const history::Block &readings) {
    if (readings.values.empty()) {
        return;
    }
    if (readings.gap || readings.period != m_period) {
        clear();
    }
    m_period = readings.period;
    m_end = readings.end() + readings.utcOffset;

    // the ones after the last one without a value
    auto last = std::find_if(readings.values.rbegin(), readings.values.rend(), [](float value) { return isnan(value); });
    if (last != readings.values.rend()) {
        clear();
    }
    m_isWithoutValue = last == readings.values.rbegin();
    if (last != readings.values.rbegin()) {
        double skipped = (double)(last.base() - readings.values.begin());
        m_times.push_back({ m_firstPosition + (double)m_values.size(), readings.time + readings.utcOffset + skipped * m_period });
    }
    m_values.insert(m_values.end(), last.base(), readings.values.end());

    // not each time, all of them are moved
    if (m_values.size() > 2 * MAX_KEPT) {
        m_firstPosition += (double)(m_values.size() - MAX_KEPT);
        m_values.erase(m_values.begin(), m_values.end() - MAX_KEPT);
        // with the last one before them
        auto next = std::upper_bound(m_times.begin(), m_times.end(), m_firstPosition, [](double position, const history::SampleTime &time) { return position < time.position; });
        m_times.erase(m_times.begin(), next - 1);
    }
}

size_t LiveSamples::getCount(double length) const {
    if (length <= 0 || m_period <= 0) {
        return MAX_SAMPLES;
    }
    return (size_t)std::clamp(round(length / m_period), 1.0, (double)MAX_SAMPLES);
}

void LiveSamples::get(double length, bool endsAtRise, history::Samples &samples, double maxEnd) const {
    size_t end = m_values.size();
    if (maxEnd < m_end) {
        // (not one more by a rounding error)
        end -= (size_t)std::min(ceil((m_end - maxEnd) / m_period - 0.501), (double)end);
    }
    size_t count = std::min(getCount(length), end);
    size_t rise = endsAtRise ? findLastRise(m_values.data() + end - count, count) : 0;
    size_t moved = count - rise;
    if (rise > 0 && (double)moved <= MAX_MOVED_PART * (double)count) {
        end -= moved;
        count = std::min(getCount(length), end);
    }
    samples.values.assign(m_values.begin() + (end - count), m_values.begin() + end);
    samples.period = m_period;
    samples.time = 0;
    if (count > 0) {
        double first = m_firstPosition + (double)(end - count);
        samples.time = history::fitSampleTimes(m_times, first, first + (double)count, samples.period);
    }
    samples.numInRange = count;
}

size_t findLastRise(const float *values, size_t count) {
    if (count == 0) {
        return 0;
    }
    auto range = std::minmax_element(values, values + count);
    double min = *range.first;
    double max = *range.second;
    double middle = (min + max) / 2;
    double low = middle - RISE_HYSTERESIS * (max - min);
    double high = middle + RISE_HYSTERESIS * (max - min);
    size_t last = 0;
    bool wasLow = false;
    // through the middle since it was low
    size_t rise = 0;
    for (size_t i = 0; i < count; i++) {
        double value = values[i];
        if (value < low) {
            wasLow = true;
        }
        if (i > 0 && values[i - 1] < middle && value >= middle) {
            rise = i;
        }
        if (wasLow && value > high) {
            last = rise;
            wasLow = false;
        }
    }
    return last;
}

} // namespace analysis
} // namespace eez
