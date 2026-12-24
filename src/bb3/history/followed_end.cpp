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

#include <bb3/history/followed_end.h>

namespace eez {
namespace history_view {

// seconds, more than the period of the slowest data that is shown evenly (the seconds of the summary)
static const double WINDOW = 1.5;
// without a call for so long it starts again
static const double MAX_PAUSE = 1;
// A delay that is too long by more than this ends at once, otherwise slowly: the end moves faster
// by this part.
static const double MAX_EXTRA_DELAY = 0.5;
static const double SPEED_UP = 0.1;

double FollowedEnd::get(double newestEnd, double now) {
    double delay = now - newestEnd;
    double elapsed = now - m_time;
    m_time = now;
    if (!m_isStarted || elapsed < 0 || elapsed > MAX_PAUSE) {
        m_isStarted = true;
        m_windowStart = now;
        m_delay = m_longest = m_previousLongest = delay;
        return newestEnd;
    }

    if (now - m_windowStart >= WINDOW) {
        m_windowStart = now;
        m_previousLongest = m_longest;
        m_longest = delay;
    }
    m_longest = std::max(m_longest, delay);
    double needed = std::max(m_longest, m_previousLongest);
    if (m_delay < needed || m_delay > needed + MAX_EXTRA_DELAY) {
        m_delay = needed;
    } else {
        m_delay = std::max(m_delay - SPEED_UP * elapsed, needed);
    }
    return now - m_delay;
}

} // namespace history_view
} // namespace eez
