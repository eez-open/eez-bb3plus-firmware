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

#include <bb3/history/range_measurement.h>

namespace eez {
namespace history {

Result RangeMeasurement::start(const Range &range) {
    const auto &[id, sourceKey, fieldName, from, to, areSamplesNeeded] = range;
    Result result = id ? getRecordingStatistics(id, sourceKey, fieldName, from, to, m_statistics)
                       : getStatistics(sourceKey, fieldName, from, to, m_statistics);
    if (result != RESULT_OK || !areSamplesNeeded) {
        return result;
    }
    return id ? openRecordingSamples(id, sourceKey, fieldName, from, to, m_samples) : openSamples(sourceKey, fieldName, from, to, m_samples);
}

uint64_t RangeMeasurement::getNumSamples() {
    return m_samples ? m_samples->getCount() : 0;
}

void RangeMeasurement::measureSamples(const std::function<bool()> &isCancelled) {
    if (m_samples) {
        analysis::measure(*m_samples, isCancelled, m_measurements);
        m_samples.reset();
    }
}

std::array<double, RangeMeasurement::NUM_VALUES> RangeMeasurement::getValues() const {
    const Statistics &s = m_statistics;
    const analysis::Measurements &m = m_measurements;
    return {
        s.getMean(), s.min, s.max, s.integral, s.time, (double)m.count, m.rms, m.acRms, m.top, m.base, m.amplitude, m.overshoot, m.undershoot,
        m.frequency, m.period, m.riseTime, m.fallTime, m.positiveWidth, m.negativeWidth, m.positiveDuty, m.negativeDuty
    };
}

} // namespace history
} // namespace eez
