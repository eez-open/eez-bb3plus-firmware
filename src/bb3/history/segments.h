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

/* The points of getData (history.h) as pieces that follow each other at an equal
period, for a client that gets many of them (FRAME_HISTORY_DATA of the push port). */

#include <stdint.h>

#include <vector>

#include <bb3/history/history.h>

namespace eez {
namespace history {

struct Segment {
    // UTC, seconds since 1970, of the start of the first point
    double time;
    // seconds of a point
    double period;
    // in the points
    uint32_t first;
    uint32_t count;
    // the points are samples of the detail (DataPoint::isSample)
    bool samples;
};

// Each point is in one segment, its time is off its place in the segment by at most
// a part of the period. The points must be in the order of their time.
std::vector<Segment> getSegments(const std::vector<DataPoint> &data);

} // namespace history
} // namespace eez
