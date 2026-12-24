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

#include <math.h>

#include <bb3/history/segments.h>

namespace eez {
namespace history {

// parts of the period
static const double MAX_TIME_ERROR = 0.25;
static const double MAX_PERIOD_ERROR = 1e-6;

std::vector<Segment> getSegments(const std::vector<DataPoint> &data) {
    std::vector<Segment> segments;
    for (size_t i = 0; i < data.size(); i++) {
        const DataPoint &point = data[i];
        if (!segments.empty()) {
            Segment &segment = segments.back();
            double time = segment.time + segment.count * segment.period;
            if (point.isSample == segment.samples &&
                fabs(point.length - segment.period) <= MAX_PERIOD_ERROR * segment.period &&
                fabs(point.time - time) <= MAX_TIME_ERROR * segment.period) {
                segment.count++;
                continue;
            }
        }
        segments.push_back({ point.time, point.length, (uint32_t)i, 1, point.isSample });
    }
    return segments;
}

} // namespace history
} // namespace eez
