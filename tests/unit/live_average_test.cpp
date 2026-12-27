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

#include <bb3/analysis/live_average.h>

#include "test.h"

using namespace eez::analysis;

static bool isNear(double value, double expected, double tolerance) {
    return fabs(value - expected) <= tolerance;
}

// of one bin
static SpectrumResult makeResult(float rms, size_t fftSize = 2) {
    SpectrumResult result;
    result.fftSize = fftSize;
    result.binWidth = 1;
    result.rms = { rms };
    result.dc = result.acRms = 0;
    return result;
}

// How many are added in some time, one analysis every period.
static int countAdded(AverageMode mode, double period, double length, double duration) {
    LiveAverager averager;
    SpectrumResult average;
    for (double time = 1000; time < 1000 + duration - period / 2; time += period) {
        averager.add(makeResult(1), mode, 64, time, length, average);
    }
    return averager.getCount();
}

TEST(live_average_adds_four_a_second) {
    CHECK(isNear(countAdded(AVERAGE_LINEAR, 0.1, 1, 10), 40, 1));
    CHECK(isNear(countAdded(AVERAGE_EXPONENTIAL, 0.116, 1, 10), 40, 1));
    // slower analyses: all of them
    CHECK_EQ(countAdded(AVERAGE_LINEAR, 0.25, 1, 10), 40);
    CHECK_EQ(countAdded(AVERAGE_LINEAR, 0.5, 1, 10), 20);
    // short samples as often as they are long
    CHECK(isNear(countAdded(AVERAGE_LINEAR, 0.1, 0.2, 10), 50, 1));
    // the peak hold: all of them
    CHECK_EQ(countAdded(AVERAGE_PEAK_HOLD, 0.1, 1, 10), 100);
}

TEST(live_average_between_two_added) {
    LiveAverager averager;
    SpectrumResult average;
    averager.add(makeResult(1), AVERAGE_LINEAR, 4, 10, 1, average);
    // the same average until the next one is added
    averager.add(makeResult(7), AVERAGE_LINEAR, 4, 10.1, 1, average);
    CHECK_EQ(averager.getCount(), 1);
    CHECK(isNear(average.rms[0], 1, 1e-6));
    averager.add(makeResult(7), AVERAGE_LINEAR, 4, 10.25, 1, average);
    CHECK_EQ(averager.getCount(), 2);
    CHECK(isNear(average.rms[0], 5, 1e-6));
    // another count or other bins start it again at once
    averager.add(makeResult(3), AVERAGE_LINEAR, 16, 10.3, 1, average);
    CHECK_EQ(averager.getCount(), 1);
    CHECK(isNear(average.rms[0], 3, 1e-6));
    averager.add(makeResult(2, 4), AVERAGE_LINEAR, 16, 10.35, 1, average);
    CHECK_EQ(averager.getCount(), 1);
    CHECK(isNear(average.rms[0], 2, 1e-6));
    averager.reset();
    averager.add(makeResult(6, 4), AVERAGE_LINEAR, 16, 10.4, 1, average);
    CHECK(isNear(average.rms[0], 6, 1e-6));
}

TEST(live_average_peak_hold) {
    LiveAverager averager;
    SpectrumResult average;
    averager.add(makeResult(1), AVERAGE_PEAK_HOLD, 0, 10, 1, average);
    averager.add(makeResult(9), AVERAGE_PEAK_HOLD, 0, 10.1, 1, average);
    averager.add(makeResult(1), AVERAGE_PEAK_HOLD, 0, 10.2, 1, average);
    CHECK(isNear(average.rms[0], 9, 1e-6));
}
