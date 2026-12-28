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

// The fingers of the points of a touch controller (src/bb3/platform/touch_tracker.h).

#include <vector>

#include <bb3/platform/touch_tracker.h>

#include "test.h"

using eez::platform::touch::TouchState;
using eez::platform::touch::TouchTracker;

namespace {

const uint32_t FRAME_MS = 16;

struct Screen {
    TouchTracker tracker;
    uint32_t timeMs = 0xFFFFFF00;
    bool releaseAtOnce = false;

    const TouchState &frame(const std::vector<TouchTracker::Point> &points) {
        timeMs += FRAME_MS;
        return tracker.update(points.data(), (int)points.size(), timeMs, releaseAtOnce);
    }

    void press(const std::vector<TouchTracker::Point> &points) {
        for (int i = 0; i < 3; i++) {
            frame(points);
        }
    }
};

} // namespace

#define CHECK_FIRST(state, x_, y_)      \
    do {                                \
        const TouchState &s_ = (state); \
        CHECK(s_.isPressed);            \
        CHECK_EQ(s_.x, x_);             \
        CHECK_EQ(s_.y, y_);             \
    } while (0)

#define CHECK_SECOND(state, x_, y_)     \
    do {                                \
        const TouchState &s_ = (state); \
        CHECK(s_.isSecondPressed);      \
        CHECK_EQ(s_.x2, x_);            \
        CHECK_EQ(s_.y2, y_);            \
    } while (0)

TEST(touch_tracker_one_finger) {
    Screen screen;
    // a single frame is not a touch
    CHECK(!screen.frame({ { 100, 200 } }).isPressed);
    CHECK(!screen.frame({}).isPressed);
    CHECK(!screen.frame({ { 100, 200 } }).isPressed);
    CHECK_FIRST(screen.frame({ { 101, 201 } }), 101, 201);
    CHECK_FIRST(screen.frame({ { 150, 210 } }), 150, 210);
    // frames without the finger that is still on the screen
    CHECK_FIRST(screen.frame({}), 150, 210);
    CHECK_FIRST(screen.frame({}), 150, 210);
    CHECK_FIRST(screen.frame({ { 160, 210 } }), 160, 210);
    // lifted
    for (int i = 0; i < 4; i++) {
        CHECK_FIRST(screen.frame({}), 160, 210);
    }
    CHECK(!screen.frame({}).isPressed);
    CHECK(!screen.tracker.getState().isSecondPressed);
    CHECK_EQ(screen.tracker.getState().finger, 0);
}

TEST(touch_tracker_release_at_once) {
    Screen screen;
    screen.press({ { 100, 200 } });
    screen.releaseAtOnce = true;
    CHECK(!screen.frame({}).isPressed);
}

TEST(touch_tracker_two_fingers_in_any_order) {
    Screen screen;
    screen.press({ { 100, 200 } });
    CHECK(!screen.frame({ { 300, 220 }, { 100, 200 } }).isSecondPressed);
    CHECK_FIRST(screen.tracker.getState(), 100, 200);
    CHECK_SECOND(screen.frame({ { 300, 220 }, { 100, 200 } }), 300, 220);
    CHECK_FIRST(screen.tracker.getState(), 100, 200);
    CHECK_SECOND(screen.frame({ { 90, 200 }, { 310, 220 } }), 310, 220);
    CHECK_FIRST(screen.tracker.getState(), 90, 200);
    CHECK_SECOND(screen.frame({ { 320, 220 }, { 80, 200 } }), 320, 220);
    CHECK_FIRST(screen.tracker.getState(), 80, 200);
    // a third one is not followed
    CHECK_SECOND(screen.frame({ { 700, 400 }, { 330, 220 }, { 70, 200 } }), 330, 220);
    CHECK_FIRST(screen.tracker.getState(), 70, 200);
    CHECK_EQ(screen.tracker.getState().finger, 0);
}

TEST(touch_tracker_two_fingers_put_down_together) {
    Screen screen;
    screen.press({ { 100, 200 }, { 300, 220 } });
    CHECK_FIRST(screen.tracker.getState(), 100, 200);
    CHECK_SECOND(screen.tracker.getState(), 300, 220);
}

TEST(touch_tracker_second_finger_lifted) {
    Screen screen;
    screen.press({ { 100, 200 } });
    screen.press({ { 100, 200 }, { 300, 220 } });
    // both stay where they are until it is known that it is lifted
    for (int i = 0; i < 4; i++) {
        CHECK_SECOND(screen.frame({ { 110, 200 } }), 300, 220);
        CHECK_FIRST(screen.tracker.getState(), 100, 200);
    }
    CHECK_FIRST(screen.frame({ { 110, 200 } }), 110, 200);
    CHECK(!screen.tracker.getState().isSecondPressed);
    CHECK_EQ(screen.tracker.getState().finger, 0);
    // another one
    screen.press({ { 500, 100 }, { 110, 200 } });
    CHECK_SECOND(screen.tracker.getState(), 500, 100);
}

TEST(touch_tracker_first_finger_lifted) {
    Screen screen;
    screen.press({ { 100, 200 } });
    screen.press({ { 100, 200 }, { 300, 220 } });
    // a frame without it
    CHECK_SECOND(screen.frame({ { 301, 220 } }), 300, 220);
    CHECK_SECOND(screen.frame({ { 302, 220 }, { 101, 200 } }), 302, 220);
    CHECK_FIRST(screen.tracker.getState(), 101, 200);
    CHECK_EQ(screen.tracker.getState().finger, 0);
    // lifted: the second one is the first one now
    for (int i = 0; i < 5; i++) {
        screen.frame({ { 305, 220 } });
    }
    CHECK_FIRST(screen.tracker.getState(), 305, 220);
    CHECK(!screen.tracker.getState().isSecondPressed);
    CHECK_EQ(screen.tracker.getState().finger, 1);
}

TEST(touch_tracker_both_fingers_lifted) {
    Screen screen;
    screen.press({ { 100, 200 } });
    screen.press({ { 100, 200 }, { 300, 220 } });
    // one a little before the other
    screen.frame({ { 300, 220 } });
    screen.frame({ { 300, 220 } });
    screen.frame({});
    CHECK_SECOND(screen.frame({}), 300, 220);
    CHECK_FIRST(screen.tracker.getState(), 100, 200);
    CHECK(!screen.frame({}).isPressed);
    CHECK(!screen.tracker.getState().isSecondPressed);
    CHECK_EQ(screen.tracker.getState().finger, 0);
    // the next touch is with one finger
    screen.press({ { 300, 220 } });
    CHECK_FIRST(screen.tracker.getState(), 300, 220);
    CHECK(!screen.tracker.getState().isSecondPressed);
}
