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

// The axes of the history page (src/bb3/history/chart_axes.h).

#include <math.h>

#include <string>
#include <vector>

#include <bb3/history/chart_axes.h>

#include "test.h"

using namespace eez;
using namespace eez::history;

#define CHECK_TEXT(a, b)                                                                                    \
    do {                                                                                                    \
        std::string a_ = (a);                                                                               \
        if (a_ != (b)) {                                                                                    \
            testFail(__FILE__, __LINE__, "%s: \"%s\" is not \"%s\"", #a, a_.c_str(), std::string(b).c_str()); \
        }                                                                                                   \
    } while (0)

static const double DAY = 86400;

static double makeTime(int day, int hour, int minute, double second) {
    // 2026-12-01 is the day 20788 since 1970
    return (20788 + day - 1) * DAY + hour * 3600 + minute * 60 + second;
}

static bool isNear(double a, double b) {
    return fabs(a - b) <= 1e-6 * fmax(1, fabs(b));
}

TEST(chart_axes_time_steps) {
    for (int i = 0; i < NUM_TIME_STEPS; i++) {
        CHECK_EQ(findTimeStep(TIME_STEPS[i]), i);
        CHECK_EQ(findTimeStep(TIME_STEPS[i] * 1.1), i);
        CHECK_EQ(findTimeStep(TIME_STEPS[i] * 0.9), i);
    }
    CHECK_EQ(findTimeStep(0), 0);
    CHECK_EQ(findTimeStep(1e9), NUM_TIME_STEPS - 1);
    // the whole of a recording has to fit, so it can have longer ones
    CHECK_TEXT(formatTimeStep(getAxisSteps(AXIS_CLOCK).front()), "5 us");
    CHECK_TEXT(formatTimeStep(getAxisSteps(AXIS_CLOCK).back()), "12 h");
    CHECK_TEXT(formatTimeStep(getAxisSteps(AXIS_ELAPSED).back()), "2 wk");
    CHECK_EQ(getAxisSteps(AXIS_ELAPSED).size(), NUM_TIME_STEPS + 4);
    CHECK_TEXT(formatTimeStep(1e-5), "10 us");
    CHECK_TEXT(formatTimeStep(1e-4), "100 us");
    CHECK_TEXT(formatTimeStep(0.05), "50 ms");
    CHECK_TEXT(formatTimeStep(30), "30 s");
    CHECK_TEXT(formatTimeStep(300), "5 min");
    CHECK_TEXT(formatTimeStep(6 * 3600), "6 h");
    CHECK_TEXT(formatTimeStep(2 * DAY), "2 d");
    CHECK_TEXT(formatTimeStep(14 * DAY), "2 wk");
}

TEST(chart_axes_time_texts) {
    double time = makeTime(22, 14, 10, 5.25);
    TimeFormat format;
    CHECK_TEXT(formatTime(time, format, 0), "14:10:05");
    CHECK_TEXT(formatTime(time, format, 3), "14:10:05.250");
    CHECK_TEXT(formatTime(time, format, 0, false), "14:10");
    // rounded up into the next minute
    CHECK_TEXT(formatTime(makeTime(22, 14, 10, 59.9996), format, 3), "14:11:00.000");
    CHECK_TEXT(formatDate(time, format, time), "22 Dec");
    CHECK_TEXT(formatDate(time, format, time + 30 * DAY), "22 Dec 2026");
    CHECK_TEXT(formatDate(makeTime(1, 0, 0, 0) - 1, format, time), "30 Nov");
    // a leap day
    CHECK_TEXT(formatDate(19782 * DAY, format, time), "29 Feb 2024");

    format.is12Hour = true;
    format.isMonthFirst = true;
    CHECK_TEXT(formatTime(time, format, 0), "2:10:05 PM");
    CHECK_TEXT(formatTime(makeTime(22, 0, 5, 0), format, 0, false), "12:05 AM");
    CHECK_TEXT(formatTime(makeTime(22, 12, 5, 0), format, 0, false), "12:05 PM");
    CHECK_TEXT(formatDate(time, format, time + 30 * DAY), "Dec 22, 2026");

    CHECK_EQ(getTimeDecimals(5), 0);
    CHECK_EQ(getTimeDecimals(0.1), 1);
    CHECK_EQ(getTimeDecimals(0.05), 2);
    CHECK_EQ(getTimeDecimals(1e-4), 4);

    CHECK_TEXT(formatDuration(0.0005), "500 us");
    CHECK_TEXT(formatDuration(0.25), "250.00 ms");
    CHECK_TEXT(formatDuration(12.5), "12.50 s");
    CHECK_TEXT(formatDuration(1050), "17 min 30 s");
    CHECK_TEXT(formatDuration(3600 * 5 + 60 * 7), "5 h 7 min");
    CHECK_TEXT(formatDuration(DAY * 2 + 3600 * 3), "2 d 3 h");
}

TEST(chart_axes_time_ticks) {
    TimeFormat format;
    double now = makeTime(22, 14, 0, 0);
    // an hour ahead of UTC
    const double offset = 3600;

    double from = makeTime(22, 23, 48, 0) - offset;
    auto ticks = getTimeTicks(from, from + 1800, 300, offset, format, now);
    CHECK_EQ(ticks.size(), 6);
    CHECK_TEXT(ticks[0].label, "23:50");
    CHECK(isNear(ticks[0].time, from + 120));
    CHECK_TEXT(ticks[2].label, "23 Dec");
    CHECK_TEXT(ticks[3].label, "00:05");

    // from itself is included, to is not
    from = makeTime(22, 12, 0, 0) - offset;
    ticks = getTimeTicks(from, from + 10, 2, offset, format, now);
    CHECK_EQ(ticks.size(), 5);
    CHECK_TEXT(ticks[1].label, "12:00:02");
    // with AM and PM at every second line
    TimeFormat format12;
    format12.is12Hour = true;
    ticks = getTimeTicks(from, from + 10, 2, offset, format12, now);
    CHECK_TEXT(ticks[0].label, "12:00:00 PM");
    CHECK_TEXT(ticks[1].label, "");

    // the parts of a second: a label at every second line
    ticks = getTimeTicks(from, from + 0.4, 0.05, offset, format, now);
    CHECK_EQ(ticks.size(), 8);
    CHECK_TEXT(ticks[0].label, "12:00:00.00");
    CHECK_TEXT(ticks[1].label, "");
    CHECK_TEXT(ticks[2].label, "12:00:00.10");

    // the same lines have the labels, also in the next minute
    ticks = getTimeTicks(from + 59, from + 61, 0.2, offset, format, now);
    CHECK_EQ(ticks.size(), 10);
    for (int i = 0; i < 10; i++) {
        CHECK_EQ(ticks[i].label.empty(), i % 2 == 0);
    }
    CHECK_TEXT(ticks[3].label, "12:00:59.6");
    CHECK_TEXT(ticks[5].label, "12:01:00.0");

    // a double has steps of 0.24 us there
    ticks = getTimeTicks(from + 12.3456, from + 12.34565, 5e-6, offset, format, now);
    CHECK_EQ(ticks.size(), 10);
    CHECK_TEXT(ticks[0].label, "12:00:12.345600");
    CHECK_TEXT(ticks[8].label, "12:00:12.345640");

    // the days start at the local midnight (21 Dec 2026)
    ticks = getTimeTicks(makeTime(20, 5, 0, 0), makeTime(24, 5, 0, 0), 12 * 3600, offset, format, now);
    CHECK_EQ(ticks.size(), 8);
    CHECK_TEXT(ticks[0].label, "12:00");
    CHECK(isNear(ticks[1].time, makeTime(21, 0, 0, 0) - offset));
    CHECK_TEXT(ticks[1].label, "21 Dec");
}

static void checkFit(float min, float max, int numDivs, bool withZero, float div, float offset, int line) {
    ValueScale scale = fitValueScale(min, max, numDivs, withZero);
    if (!isNear(scale.div, div) || !isNear(scale.offset, offset)) {
        testFail(__FILE__, line, "%g - %g: div %g, offset %g", min, max, scale.div, scale.offset);
    }
}
#define CHECK_FIT(...) checkFit(__VA_ARGS__, __LINE__)

TEST(chart_axes_value_scale) {
    CHECK_FIT(0, 12, 2, true, 10, 0);
    CHECK_FIT(11.9f, 12.1f, 2, true, 10, 0);
    CHECK_FIT(0, 2.05f, 2, true, 1, 0);
    // a noise below zero doesn't add a division
    CHECK_FIT(-0.001f, 1.9f, 2, true, 1, 0);
    CHECK_FIT(-3, 2, 2, true, 5, -5);
    CHECK_FIT(-3, -1, 2, true, 2, -4);
    // without the zero
    CHECK_FIT(11.98f, 12.02f, 2, false, 0.02f, 11.98f);
    CHECK_FIT(5, 5, 4, false, 5e-5f, 5);
    CHECK_FIT(0, 0, 2, false, 1e-6f, 0);
    // with the zero the scale of a zero, and not finer than 0.001
    CHECK_FIT(0, 0, 2, true, 1, 0);
    CHECK_FIT(-2e-5f, 3e-5f, 2, true, 0.001f, 0);
    CHECK_FIT(NAN, NAN, 2, true, 1, 0);

    // everything in the range is in the lane, with the finest div or the one after it
    for (float min = -7.3f; min < 8; min += 0.37f) {
        for (float range = 0.01f; range < 30; range *= 1.7f) {
            ValueScale scale = fitValueScale(min, min + range, 3, false);
            CHECK(scale.offset - SCALE_MARGIN * scale.div <= min);
            CHECK(scale.offset + (3 + SCALE_MARGIN) * scale.div >= min + range);
            CHECK(scale.div * 3 < range * 5.1f);
        }
    }

    CHECK(isNear(stepDiv(1, 1), 2));
    CHECK(isNear(stepDiv(2, 1), 5));
    CHECK(isNear(stepDiv(5, 1), 10));
    CHECK(isNear(stepDiv(1, -1), 0.5));
    CHECK(isNear(stepDiv(0.001f, -4), 5e-5));
    CHECK(isNear(stepDiv(3, 1), 5));
    CHECK(isNear(stepDiv(3, -1), 2));
}

TEST(chart_axes_fixed_range) {
    auto isScale = [](const ValueScale &scale, double div, double offset) {
        return fabs(scale.div - div) < 1e-6 * div && fabs(scale.offset - offset) < 1e-5 * div;
    };
    // its divisions as they were set
    CHECK(isScale(getRangeScale(0, 5, 5), 1, 0));
    CHECK(isScale(getRangeScale(-0.4f, 0.4f, 8), 0.1, -0.4));
    CHECK(isScale(getRangeScale(0.3f, 2.3f, 5), 0.4, 0.3));
    CHECK(isScale(getRangeScale(0, 3, 2), 1.5, 0));
    // or lines at round values
    CHECK(isScale(getRangeScale(0, 3.3f, 5), 1, 0));
    CHECK(isScale(getRangeScale(0.123f, 1.323f, 2), 0.5, 0.5));
    CHECK(isScale(getRangeScale(-1234, 5678, 4), 2000, 0));
    // not a range
    CHECK(isScale(getRangeScale(1, 1, 4), 1, 0));
    CHECK(isScale(getRangeScale(-INFINITY, 1, 4), 1, 0));

    CHECK(isNear(roundDiv(0.33f), 0.35) && isNear(roundDiv(2), 2) && isNear(roundDiv(9.9f), 10) && isNear(roundDiv(0), 1));
}

TEST(chart_axes_value_texts) {
    CHECK_EQ(getValueDecimals({ 10, 0 }, 2), 3);
    CHECK_EQ(getValueDecimals({ 1, 0 }, 2), 4);
    CHECK_EQ(getValueDecimals({ 0.001f, 12 }, 2), 4);
    CHECK_EQ(getValueDecimals({ 100, 0 }, 2), 2);
    CHECK_EQ(getValueDecimals({ 0.001f, 0 }, 2), 4);
    CHECK_EQ(getValueDecimals({ 1e-5f, 0 }, 2), 6);
    CHECK_TEXT(formatValue(12.0034, UNIT_VOLT, 3), "12.003 V");
    CHECK_TEXT(formatValue(-0.0001, UNIT_VOLT, 3), "0.000 V");
    CHECK_TEXT(formatValue(NAN, UNIT_VOLT, 3), "---");
    CHECK_TEXT(formatValue(5, UNIT_NONE, 0), "5");
    CHECK_TEXT(formatLevel(20, 10, UNIT_VOLT), "20 V");
    CHECK_TEXT(formatLevel(0.5, 0.5f, UNIT_AMPER), "0.5 A");
    CHECK_TEXT(formatLevel(1, 0.5f, UNIT_AMPER), "1.0 A");
    CHECK_TEXT(formatLevel(0.002, 0.002f, UNIT_AMPER), "0.002 A");
    CHECK_TEXT(formatLevel(12.25, 1, UNIT_VOLT), "12.25 V");
    CHECK_TEXT(formatTotal(2.4921, UNIT_WATT_HOUR), "2.492 Wh");
    CHECK_TEXT(formatTotal(0.2083, UNIT_AMPER_HOUR), "208.3 mAh");
    CHECK_TEXT(formatTotal(1234.5, UNIT_WATT_HOUR), "1234 Wh");
}

////////////////////////////////////////////////////////////////////////////////

static std::string getLabels(const std::vector<TimeTick> &ticks) {
    std::string labels;
    for (const auto &tick : ticks) {
        labels += (labels.empty() ? "" : ",") + tick.label;
    }
    return labels;
}

TEST(chart_axes_elapsed) {
    HorizontalAxis axis;
    axis.type = AXIS_ELAPSED;
    axis.length = 20;
    CHECK_TEXT(formatPosition(axis, 12.5, 0.01), "12.50 s");
    CHECK_TEXT(getLabels(getAxisTicks(axis, 0, 5, 1, 80)), "0 s,1 s,2 s,3 s,4 s");
    axis.length = 600;
    CHECK_TEXT(formatPosition(axis, 62.96, 0.1), "1:03.0");
    CHECK_TEXT(formatPosition(axis, 5, 1), "0:05");
    axis.length = 7200;
    CHECK_TEXT(formatPosition(axis, 3723.5, 0.1), "1:02:03.5");
    axis.length = 100000;
    CHECK_TEXT(formatPosition(axis, 86400 + 7384, 1), "1 d 2:03:04");
    CHECK_TEXT(formatPosition(axis, 7384, 1), "2:03:04");
}

TEST(chart_axes_value_axis) {
    HorizontalAxis axis;
    axis.type = AXIS_VALUE;
    axis.unit = UNIT_VOLT;
    CHECK_TEXT(formatPosition(axis, 0.25, 0.001), "0.250 V");
    CHECK_TEXT(formatAxisStep(axis, 0.2), "0.2 V");
    auto ticks = getAxisTicks(axis, -0.1, 0.5, 0.2, 80);
    CHECK_EQ(ticks.size(), 3);
    CHECK_TEXT(getLabels(ticks), "0.0 V,0.2 V,0.4 V");
    CHECK(isNear(ticks[1].time, 0.2));

    const auto &steps = getAxisSteps(AXIS_VALUE);
    CHECK(isNear(steps[findLongerStep(steps, 0.21)], 0.5));
    CHECK(isNear(steps[findLongerStep(steps, 0.2)], 0.2));
    CHECK_EQ(findLongerStep(steps, 1e300), steps.size() - 1);
}

TEST(chart_axes_logarithmic) {
    HorizontalAxis axis;
    axis.type = AXIS_LOGARITHMIC;
    axis.unit = UNIT_HERTZ;
    CHECK_TEXT(formatPosition(axis, 2, 0.01), "100 Hz");
    CHECK_TEXT(formatPosition(axis, 4.0969, 0.01), "12.5 kHz");
    CHECK_TEXT(formatAxisStep(axis, 0.5), "0.5 dec");
    // the decades, with 2 and 5 between them when there is room
    CHECK_TEXT(getLabels(getAxisTicks(axis, 0, 5, 1, 40)), "1 Hz,,100 Hz,,10 kHz");
    CHECK_TEXT(getLabels(getAxisTicks(axis, 0, 3, 1, 80)), "1 Hz,,,10 Hz,,,100 Hz,,");
    CHECK_TEXT(getLabels(getAxisTicks(axis, 0, 1, 0.5, 200)), "1 Hz,2 Hz,,,5 Hz,,,,");

    auto levels = getLogarithmicLevels(-4, 0, 5, UNIT_AMPER);
    CHECK_EQ(levels.size(), 5);
    CHECK_TEXT(levels[0].second, "0.0001 A");
    CHECK_TEXT(levels[4].second, "1 A");
    levels = getLogarithmicLevels(-0.1f, 1.1f, 5, UNIT_VOLT);
    CHECK_EQ(levels.size(), 4);
    CHECK_TEXT(levels[1].second, "2 V");
    CHECK_TEXT(levels[3].second, "10 V");
    CHECK_EQ(getLogarithmicLevels(-10, 0, 5, UNIT_VOLT).size() <= 5, true);

    CHECK_TEXT(formatDigits(0.000125, 4, UNIT_AMPER), "0.000125 A");
    CHECK_TEXT(formatDigits(2.5e6, 4, UNIT_HERTZ), "2.5 MHz");
    CHECK_TEXT(formatDigits(0, 4, UNIT_VOLT), "0 V");
}
