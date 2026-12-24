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
namespace history_view {

// The end of a chart that follows the newest data. The data comes in parts, e.g. 10 times a second:
// a chart that ends with the newest one moves in steps, and its grid seems to go back when a step is a
// little shorter than its divisions. This end moves evenly, as late as the data needs to be there
// in time.
class FollowedEnd {
public:
    // newestEnd: the end of the newest data, now: the time now (seconds, they can have different
    // starts). Called in every frame. The end is never after newestEnd and doesn't go back if
    // newestEnd doesn't.
    double get(double newestEnd, double now);
    // The next one is newestEnd.
    void reset() {
        m_isStarted = false;
    }

private:
    bool m_isStarted = false;
    double m_time = 0;
    double m_delay = 0;
    // The longest delay of the data since m_windowStart, and in the window before it.
    double m_windowStart = 0;
    double m_longest = 0;
    double m_previousLongest = 0;
};

} // namespace history_view
} // namespace eez
