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

#include <bb3/analysis/live_average.h>

#include <algorithm>

namespace eez {
namespace analysis {

void LiveAverager::reset() {
    m_averager.reset();
    m_average = SpectrumResult();
}

void LiveAverager::add(const SpectrumResult &result, AverageMode mode, int count, double time, double length, SpectrumResult &average) {
    if (mode == AVERAGE_PEAK_HOLD) {
        m_averager.add(result, mode, count, average);
        return;
    }
    if (!m_averager.isContinuedBy(result, mode, count)) {
        m_pacer.reset();
    }
    if (m_pacer.take(time, std::min(AVERAGE_INTERVAL, length))) {
        m_averager.add(result, mode, count, m_average);
    }
    average = m_average;
}

} // namespace analysis
} // namespace eez
