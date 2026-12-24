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

#include <algorithm>

#include <bb3/history/followed_end.h>

#include "test.h"

using eez::history_view::FollowedEnd;

static const double FRAME = 1.0 / 60;

// The data is there every period, the delay after its end. Returns the longest step of the end in a
// frame, after it has moved for 3 s.
static double follow(FollowedEnd &end, double &now, double period, double delay, double duration) {
    double longestStep = 0;
    double last = -INFINITY;
    for (double start = now; now < start + duration; now += FRAME) {
        double newest = floor((now - delay) / period) * period;
        double time = end.get(newest, now);
        CHECK(time >= last - 1e-9 && time <= newest + 1e-9);
        // the longer delay of the data before it is over
        if (now > start + 3.1) {
            CHECK(time > newest - period - 2 * FRAME - 0.5);
            longestStep = std::max(longestStep, time - last);
        }
        last = time;
    }
    return longestStep;
}

TEST(followed_end_moves_evenly) {
    FollowedEnd end;
    double now = 1000;
    // the samples, then the seconds of the summary
    CHECK(follow(end, now, 0.1, 0.02, 10) < 1.2 * FRAME);
    CHECK(follow(end, now, 1, 0.2, 10) < 1.2 * FRAME);
    // the samples again: not as late as before
    CHECK(follow(end, now, 0.1, 0.02, 10) < 1.2 * FRAME);
    CHECK(end.get(now - 0.02, now) > now - 0.2);
}

TEST(followed_end_waits_for_the_data) {
    FollowedEnd end;
    CHECK(end.get(10, 500) == 10);
    CHECK(end.get(10, 500.5) == 10 && end.get(10, 501) == 10);
    CHECK(fabs(end.get(11, 501.1) - 10.1) < 1e-9);
    // it was not shown for some time
    CHECK(end.get(20, 510) == 20);
    end.reset();
    CHECK(end.get(20.5, 510.1) == 20.5);
}
