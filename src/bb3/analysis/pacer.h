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

namespace eez {
namespace analysis {

// Takes about one in every interval of something that comes more often.
class Pacer {
public:
    // The next one is taken.
    void reset() {
        m_isStarted = false;
    }

    // time and interval: seconds
    bool take(double time, double interval) {
        if (m_isStarted && time < m_nextTime - MAX_EARLY) {
            return false;
        }
        // Not from the time of this one, so the mean interval is right. After a delay: from now.
        bool isLate = !m_isStarted || time >= m_nextTime + interval;
        m_nextTime = (isLate ? time : m_nextTime) + interval;
        m_isStarted = true;
        return true;
    }

private:
    // One up to that much too early is taken too, seconds: half the time between two live
    // analyses, so the nearest one is taken.
    static constexpr double MAX_EARLY = 0.05;

    bool m_isStarted = false;
    double m_nextTime = 0;
};

} // namespace analysis
} // namespace eez
