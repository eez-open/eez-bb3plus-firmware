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

#include <bb3/platform/touch_tracker.h>

namespace eez {
namespace platform {
namespace touch {

// A finger is down after so many frames with it, one after another.
static const int PRESS_FRAMES = 2;
// A finger is lifted after so long without it.
static const uint32_t RELEASE_TIME_MS = 50;

static int64_t getDistance(const TouchTracker::Point &point, int x, int y) {
    int64_t dx = point.x - x;
    int64_t dy = point.y - y;
    return dx * dx + dy * dy;
}

static int findNearest(const TouchTracker::Point *points, int count, int x, int y) {
    int nearest = 0;
    for (int i = 1; i < count; i++) {
        if (getDistance(points[i], x, y) < getDistance(points[nearest], x, y)) {
            nearest = i;
        }
    }
    return nearest;
}

bool TouchTracker::isLifted(uint32_t timeMs, bool releaseAtOnce) {
    if (!m_isMissing) {
        m_isMissing = true;
        m_missingSince = timeMs;
    }
    if (!releaseAtOnce && timeMs - m_missingSince < RELEASE_TIME_MS) {
        return false;
    }
    m_isMissing = false;
    return true;
}

void TouchTracker::setFirst(const Point &point) {
    m_state.x = point.x;
    m_state.y = point.y;
}

void TouchTracker::setSecond(const Point &point) {
    m_state.x2 = point.x;
    m_state.y2 = point.y;
}

// Only the first finger is down. Another point is the second one when it stays.
void TouchTracker::updateOne(const Point *points, int count) {
    int first = findNearest(points, count, m_state.x, m_state.y);
    setFirst(points[first]);
    if (count == 1) {
        m_secondFrames = 0;
    } else if (++m_secondFrames >= PRESS_FRAMES) {
        m_secondFrames = 0;
        m_state.isSecondPressed = true;
        setSecond(points[first == 0 ? 1 : 0]);
    }
}

void TouchTracker::updateTwo(const Point *points, int count, uint32_t timeMs, bool releaseAtOnce) {
    if (count == 1) {
        // Until one of them is lifted both stay where they are: the distance between them is not known.
        if (!isLifted(timeMs, releaseAtOnce)) {
            return;
        }
        m_state.isSecondPressed = false;
        m_secondFrames = 0;
        if (getDistance(points[0], m_state.x2, m_state.y2) < getDistance(points[0], m_state.x, m_state.y)) {
            m_state.finger++;
        }
        setFirst(points[0]);
        return;
    }

    m_isMissing = false;
    int first = 0;
    int second = 1;
    int64_t shortest = -1;
    for (int i = 0; i < count; i++) {
        for (int j = 0; j < count; j++) {
            int64_t distance = getDistance(points[i], m_state.x, m_state.y) + getDistance(points[j], m_state.x2, m_state.y2);
            if (i != j && (shortest < 0 || distance < shortest)) {
                shortest = distance;
                first = i;
                second = j;
            }
        }
    }
    setFirst(points[first]);
    setSecond(points[second]);
}

const TouchState &TouchTracker::update(const Point *points, int count, uint32_t timeMs, bool releaseAtOnce) {
    if (count == 0) {
        m_firstFrames = 0;
        m_secondFrames = 0;
        // until then they are where they were the last time
        if (m_state.isPressed && isLifted(timeMs, releaseAtOnce)) {
            m_state.isPressed = false;
            m_state.isSecondPressed = false;
        }
    } else if (!m_state.isPressed) {
        // (a second finger put down with the first one)
        m_secondFrames = count > 1 ? m_secondFrames + 1 : 0;
        if (++m_firstFrames >= PRESS_FRAMES) {
            m_state.isPressed = true;
            m_isMissing = false;
            setFirst(points[0]);
        }
    } else if (!m_state.isSecondPressed) {
        m_isMissing = false;
        updateOne(points, count);
    } else {
        updateTwo(points, count, timeMs, releaseAtOnce);
    }
    return m_state;
}

} // namespace touch
} // namespace platform
} // namespace eez
