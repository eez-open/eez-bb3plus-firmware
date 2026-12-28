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

#include <stdint.h>

#include <eez/platform/touch.h>

namespace eez {
namespace platform {
namespace touch {

// The first and the second finger of the points a touch controller reports. The order of the points
// can change when a finger is lifted, and a frame can miss a finger that is still on the screen, so
// the fingers are followed by their positions and a finger is lifted only after some time without it.
// More than two fingers are not followed.
class TouchTracker {
public:
    struct Point {
        int x;
        int y;
    };

    // The points of a frame. releaseAtOnce: a finger that is missing is lifted now.
    const TouchState &update(const Point *points, int count, uint32_t timeMs, bool releaseAtOnce);

    const TouchState &getState() const {
        return m_state;
    }

private:
    TouchState m_state = {};
    // frames with a finger that is not down yet
    int m_firstFrames = 0;
    int m_secondFrames = 0;
    bool m_isMissing = false;
    uint32_t m_missingSince = 0;

    bool isLifted(uint32_t timeMs, bool releaseAtOnce);
    void setFirst(const Point &point);
    void setSecond(const Point &point);
    void updateOne(const Point *points, int count);
    void updateTwo(const Point *points, int count, uint32_t timeMs, bool releaseAtOnce);
};

} // namespace touch
} // namespace platform
} // namespace eez
