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

// The axes of the history page: the steps of the time per division, the grid lines
// of the time with their labels, the scales of the values, and the texts of the times
// and the values. The horizontal axis of a recording can also be something else than the time.

#include <math.h>
#include <stdint.h>

#include <string>
#include <utility>
#include <vector>

#include <eez/core/unit.h>

namespace eez {
namespace history {

////////////////////////////////////////////////////////////////////////////////
// The time

// seconds per division: 1-2-5 up to a second, then round parts of a minute, an hour and a
// day
extern const double TIME_STEPS[];
extern const int NUM_TIME_STEPS;

// the index of the step nearest to the seconds
int findTimeStep(double seconds);
// "100 us", "5 min", "2 wk"
std::string formatTimeStep(double seconds);

struct TimeFormat {
    bool isMonthFirst = false;
    bool is12Hour = false;
};

// The local time (seconds since 1970): "14:10:05.250", "2:10:05 PM", with decimals (0 - 6) of
// the second.
std::string formatTime(double localTime, const TimeFormat &format, int decimals, bool withSeconds = true);
// "22 Dec", "Dec 22", with the year if it is not the year of now: "22 Dec 2025"
std::string formatDate(double localTime, const TimeFormat &format, double localNow);
// the decimals of the second that a time in steps of that many seconds needs
int getTimeDecimals(double seconds);

// "17 min 30 s", "1.25 s", "2 d 3 h": the two largest parts
std::string formatDuration(double seconds);

struct TimeTick {
    double time;
    std::string label; // can be empty
};
// The grid lines in from <= time < to, at the multiples of the step (one of TIME_STEPS) in the
// local time, which is time + utcOffset. The midnights have the date.
std::vector<TimeTick> getTimeTicks(double from, double to, double step, double utcOffset, const TimeFormat &format, double localNow);

////////////////////////////////////////////////////////////////////////////////
// The horizontal axis

enum AxisType {
    // the time of the day and the date: the functions above
    AXIS_CLOCK,
    // the time from the start of a recording
    AXIS_ELAPSED,
    // e.g. a voltage
    AXIS_VALUE,
    // the same, the position on the axis is its decimal logarithm
    AXIS_LOGARITHMIC
};

struct HorizontalAxis {
    AxisType type = AXIS_CLOCK;
    // of AXIS_VALUE and AXIS_LOGARITHMIC
    Unit unit = UNIT_NONE;
    // Of AXIS_ELAPSED, seconds: the texts have the minutes, the hours and the days if it is
    // so long.
    double length = 0;

    bool isTime() const {
        return type == AXIS_CLOCK || type == AXIS_ELAPSED;
    }
};

// what a division can be: TIME_STEPS, of AXIS_ELAPSED then whole days and weeks, or 1-2-5 steps
const std::vector<double> &getAxisSteps(AxisType type);
// the index of the first step that is not shorter, the last one if there is none
int findLongerStep(const std::vector<double> &steps, double value);
// "5 min", "0.2 V", "0.5 dec"
std::string formatAxisStep(const HorizontalAxis &axis, double step);

// Not of AXIS_CLOCK: "12.50 s", "1:02:03.5", "1 d 2:03:04", "0.250 V". The resolution is
// how far from each other two positions can be.
std::string formatPosition(const HorizontalAxis &axis, double position, double resolution);
// The grid lines in from <= position < to (not of AXIS_CLOCK), at the multiples of the
// step, or at the decades and the values between them if there is room.
std::vector<TimeTick> getAxisTicks(const HorizontalAxis &axis, double from, double to, double step, double pixelsPerDivision);

////////////////////////////////////////////////////////////////////////////////
// The values

struct ValueScale {
    float div = 1; // per division
    float offset = 0; // the value of the lowest division line

    bool operator==(const ValueScale &scale) const {
        return div == scale.div && offset == scale.offset;
    }
};

// A lane is this part of a division longer than its divisions, below the lowest and above
// the highest line, so a value at a line is not at the edge.
static const float SCALE_MARGIN = 0.15f;

// The scale with numDivs divisions, div 1-2-5 and the offset a multiple of div, that the
// values from min to max fit in, the finest one. withZero: also 0, and div is at least
// 0.001, or 1 if all the values are zero.
ValueScale fitValueScale(float min, float max, int numDivs, bool withZero);
// the next 1-2-5 step up (steps > 0) or down
float stepDiv(float div, int steps);
// The nearest value with one digit, or with one and a half of its unit: 0.33 is 0.35.
float roundDiv(float div);
// The lines of a range that stays as it is, the first one is the offset: from its minimum if a part of it
// (there are numDivs of them) is as roundDiv and the minimum is not less round, otherwise at the multiples of
// a 1-2-5 step.
ValueScale getRangeScale(float min, float max, int numDivs);

// The decimals of the values on the scale: about five digits but at
// most four decimals, or enough for its divisions.
int getValueDecimals(const ValueScale &scale, int numDivs);
// "12.003 V"
std::string formatValue(double value, Unit unit, int decimals);
// with so many digits from the first one that is not zero, without zeros at the end:
// "0.000125 A", a frequency also in kHz and MHz: "12.5 kHz"
std::string formatDigits(double value, int digits, Unit unit);
// the label of a line of the scale, without zeros at the end: "0.5 A"
std::string formatLevel(double value, float div, Unit unit);
// The lines of a logarithmic lane from min to max, the decimal logarithms of the values: the
// decades, or also 2 and 5 times them if there are few. At most so many.
std::vector<std::pair<float, std::string>> getLogarithmicLevels(float min, float max, int maxLevels, Unit unit);
// four digits, in the unit or its thousandth: "208.3 mAh"
std::string formatTotal(double value, Unit unit);

} // namespace history
} // namespace eez
