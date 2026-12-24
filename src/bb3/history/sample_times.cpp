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

#include <bb3/history/sample_times.h>

#include <math.h>

#include <algorithm>

namespace eez {
namespace history {

// seconds
static const double MIN_LENGTH = 1;
// how far a time can be from the line, seconds
static const double MAX_DEVIATION = 1e-3;

double fitSampleTimes(const std::vector<SampleTime> &times, double first, double end, double &period) {
    auto begin = std::upper_bound(times.begin(), times.end(), first, [](double position, const SampleTime &other) { return position < other.position; }) - 1;
    auto last = std::lower_bound(begin, times.end(), end, [](const SampleTime &other, double position) { return other.position < position; });
    double startTime = begin->time + (first - begin->position) * period;
    double count = (double)(last - begin);
    if (count < 2 || (last - 1)->time - begin->time < MIN_LENGTH) {
        return startTime;
    }

    // the line of the least squares, from the first one so that nothing is rounded
    double meanPosition = 0;
    double meanTime = 0;
    for (auto it = begin; it != last; it++) {
        meanPosition += (it->position - begin->position) / count;
        meanTime += (it->time - begin->time) / count;
    }
    double sumOfProducts = 0;
    double sumOfSquares = 0;
    for (auto it = begin; it != last; it++) {
        double position = it->position - begin->position - meanPosition;
        sumOfProducts += position * (it->time - begin->time - meanTime);
        sumOfSquares += position * position;
    }
    double realPeriod = sumOfProducts / sumOfSquares;
    if (!(fabs(realPeriod / period - 1) <= MAX_CLOCK_ERROR)) {
        return startTime;
    }
    auto getTime = [&](double position) { return begin->time + meanTime + (position - begin->position - meanPosition) * realPeriod; };
    if (std::any_of(begin, last, [&](const SampleTime &it) { return fabs(getTime(it.position) - it.time) > MAX_DEVIATION; })) {
        return startTime;
    }
    period = realPeriod;
    return getTime(first);
}

} // namespace history
} // namespace eez
