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

#include <eez/conf-internal.h>

#include <stdio.h>
#include <string.h>

#include <algorithm>

#include <bb3/history/chart_axes.h>

namespace eez {
namespace history {

static const double MINUTE = 60;
static const double HOUR = 3600;
static const double DAY = 86400;

const double TIME_STEPS[] = {
    5e-6, 1e-5, 2e-5, 5e-5, 1e-4, 2e-4, 5e-4, 1e-3, 2e-3, 5e-3, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5,
    1, 2, 5, 10, 30,
    1 * MINUTE, 2 * MINUTE, 5 * MINUTE, 10 * MINUTE, 30 * MINUTE,
    1 * HOUR, 2 * HOUR, 6 * HOUR, 12 * HOUR
};
const int NUM_TIME_STEPS = sizeof(TIME_STEPS) / sizeof(TIME_STEPS[0]);

int findTimeStep(double seconds) {
    int nearest = 0;
    for (int i = 1; i < NUM_TIME_STEPS; i++) {
        if (seconds > sqrt(TIME_STEPS[i - 1] * TIME_STEPS[i])) {
            nearest = i;
        }
    }
    return nearest;
}

static std::string format(const char *text, double value, const char *unit) {
    char buffer[48];
    snprintf(buffer, sizeof(buffer), text, value, unit);
    return buffer;
}

std::string formatTimeStep(double seconds) {
    static const struct {
        double seconds;
        const char *name;
    } UNITS[] = {
        { 7 * DAY, "wk" }, { DAY, "d" }, { HOUR, "h" }, { MINUTE, "min" }, { 1, "s" }, { 1e-3, "ms" }, { 1e-6, "us" }
    };
    for (const auto &unit : UNITS) {
        if (seconds >= unit.seconds * 0.999) {
            return format("%g %s", round(seconds / unit.seconds * 1000) / 1000, unit.name);
        }
    }
    return format("%g %s", seconds, "s");
}

////////////////////////////////////////////////////////////////////////////////

struct LocalTime {
    int year;
    int month; // 1 - 12
    int day; // 1 - 31
    int hour;
    int minute;
    int second;
};

// The date of the Gregorian calendar (http://howardhinnant.github.io/date_algorithms.html).
static LocalTime breakTime(int64_t time) {
    int64_t days = (int64_t)floor((double)time / DAY);
    int seconds = (int)(time - days * (int64_t)DAY);
    int64_t z = days + 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    int64_t dayOfEra = z - era * 146097;
    int64_t yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    int64_t dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
    int64_t m = (5 * dayOfYear + 2) / 153;
    LocalTime result;
    result.day = (int)(dayOfYear - (153 * m + 2) / 5 + 1);
    result.month = (int)(m < 10 ? m + 3 : m - 9);
    result.year = (int)(yearOfEra + era * 400 + (result.month <= 2 ? 1 : 0));
    result.hour = seconds / 3600;
    result.minute = seconds / 60 % 60;
    result.second = seconds % 60;
    return result;
}

std::string formatTime(double localTime, const TimeFormat &timeFormat, int decimals, bool withSeconds) {
    static const double POWERS[] = { 1, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6 };
    decimals = std::clamp(decimals, 0, 6);
    // rounded before it is broken down: not "14:10:60"
    double power = POWERS[decimals];
    double whole = floor(localTime);
    double fraction = round((localTime - whole) * power);
    if (fraction >= power) {
        whole += 1;
        fraction = 0;
    }
    LocalTime time = breakTime((int64_t)whole);

    int hour = timeFormat.is12Hour ? (time.hour + 11) % 12 + 1 : time.hour;
    char text[48];
    snprintf(text, sizeof(text), timeFormat.is12Hour ? "%d:%02d" : "%02d:%02d", hour, time.minute);
    std::string result = text;
    if (withSeconds) {
        snprintf(text, sizeof(text), ":%02d", time.second);
        result += text;
        if (decimals > 0) {
            snprintf(text, sizeof(text), ".%0*d", decimals, (int)fraction);
            result += text;
        }
    }
    if (timeFormat.is12Hour) {
        result += time.hour < 12 ? " AM" : " PM";
    }
    return result;
}

std::string formatDate(double localTime, const TimeFormat &timeFormat, double localNow) {
    static const char *const MONTHS[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    LocalTime time = breakTime((int64_t)floor(localTime));
    const char *month = MONTHS[time.month - 1];
    char text[48];
    if (timeFormat.isMonthFirst) {
        snprintf(text, sizeof(text), "%s %d", month, time.day);
    } else {
        snprintf(text, sizeof(text), "%d %s", time.day, month);
    }
    std::string result = text;
    if (time.year != breakTime((int64_t)floor(localNow)).year) {
        snprintf(text, sizeof(text), timeFormat.isMonthFirst ? ", %d" : " %d", time.year);
        result += text;
    }
    return result;
}

int getTimeDecimals(double seconds) {
    int decimals = 0;
    while (decimals < 6 && seconds < 0.999) {
        seconds *= 10;
        decimals++;
    }
    return decimals;
}

std::string formatDuration(double seconds) {
    if (!(seconds >= 0)) {
        return "";
    }
    if (seconds < MINUTE) {
        if (seconds >= 1) {
            return format("%.2f %s", seconds, "s");
        }
        return seconds >= 1e-3 ? format("%.2f %s", seconds * 1e3, "ms") : format("%.0f %s", seconds * 1e6, "us");
    }
    int64_t total = (int64_t)round(seconds);
    char text[48];
    if (total < (int64_t)HOUR) {
        snprintf(text, sizeof(text), "%d min %d s", (int)(total / 60), (int)(total % 60));
    } else if (total < (int64_t)DAY) {
        snprintf(text, sizeof(text), "%d h %d min", (int)(total / 3600), (int)(total / 60 % 60));
    } else {
        snprintf(text, sizeof(text), "%d d %d h", (int)(total / 86400), (int)(total / 3600 % 24));
    }
    return text;
}

std::vector<TimeTick> getTimeTicks(double from, double to, double step, double utcOffset, const TimeFormat &timeFormat, double localNow) {
    std::vector<TimeTick> ticks;
    // Below a minute from the start of the minute: a multiple of 5 us since 1970 is not exact. (Every
    // such step is in a minute an even number of times, so the lines with the labels stay the same.)
    double origin = step < MINUTE ? floor((from + utcOffset) / MINUTE) * MINUTE : 0;
    int64_t first = (int64_t)ceil((from + utcOffset - origin) / step - 1e-9);
    int decimals = getTimeDecimals(step);
    for (int64_t i = first;; i++) {
        double local = origin + (double)i * step;
        double time = local - utcOffset;
        if (time >= to) {
            break;
        }
        TimeTick tick;
        tick.time = time;
        bool isMidnight = fabs(local - round(local / DAY) * DAY) < 1e-6;
        if (isMidnight) {
            tick.label = formatDate(round(local), timeFormat, localNow);
        } else if (i % 2 == 0 || (step >= 1 && !(timeFormat.is12Hour && step < MINUTE))) {
            // the longer labels are too long for every line
            tick.label = formatTime(local, timeFormat, decimals, step < MINUTE);
        }
        ticks.push_back(tick);
    }
    return ticks;
}

////////////////////////////////////////////////////////////////////////////////

const std::vector<double> &getAxisSteps(AxisType type) {
    static const std::vector<double> times(TIME_STEPS, TIME_STEPS + NUM_TIME_STEPS);
    // the whole of a long recording has to fit in the chart
    static const std::vector<double> elapsedTimes = [] {
        std::vector<double> steps = times;
        steps.insert(steps.end(), { 1 * DAY, 2 * DAY, 7 * DAY, 14 * DAY });
        return steps;
    }();
    static const std::vector<double> decades = { 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1, 2, 5 };
    static const std::vector<double> values = [] {
        std::vector<double> steps;
        for (int decade = -9; decade <= 9; decade++) {
            for (double mantissa : { 1, 2, 5 }) {
                steps.push_back(decade < 0 ? mantissa / pow(10, -decade) : mantissa * pow(10, decade));
            }
        }
        return steps;
    }();
    switch (type) {
    case AXIS_VALUE: return values;
    case AXIS_LOGARITHMIC: return decades;
    case AXIS_ELAPSED: return elapsedTimes;
    default: return times;
    }
}

int findLongerStep(const std::vector<double> &steps, double value) {
    auto step = std::lower_bound(steps.begin(), steps.end(), value * (1 - 1e-6));
    return (int)(std::min(step, steps.end() - 1) - steps.begin());
}

static std::string addUnit(const char *number, Unit unit);

std::string formatAxisStep(const HorizontalAxis &axis, double step) {
    if (axis.isTime()) {
        return formatTimeStep(step);
    }
    char number[48];
    snprintf(number, sizeof(number), "%g", step);
    return axis.type == AXIS_LOGARITHMIC ? std::string(number) + " dec" : addUnit(number, axis.unit);
}

static std::string formatElapsed(double seconds, double length, int decimals) {
    char text[64];
    if (length < MINUTE) {
        snprintf(text, sizeof(text), "%.*f s", decimals, seconds);
        return text;
    }
    double power = pow(10, decimals);
    double total = round(fabs(seconds) * power);
    int64_t whole = (int64_t)floor(total / power);
    int fraction = (int)(total - (double)whole * power);

    std::string result = seconds < 0 && total > 0 ? "-" : "";
    int days = (int)(whole / (int64_t)DAY);
    int hours = (int)(whole / 3600 % 24);
    int minutes = (int)(whole / 60 % 60);
    if (length >= DAY && days > 0) {
        result += std::to_string(days) + " d ";
    }
    if (length >= HOUR) {
        snprintf(text, sizeof(text), "%d:%02d:%02d", hours, minutes, (int)(whole % 60));
    } else {
        snprintf(text, sizeof(text), "%d:%02d", minutes, (int)(whole % 60));
    }
    result += text;
    if (decimals > 0) {
        snprintf(text, sizeof(text), ".%0*d", decimals, fraction);
        result += text;
    }
    return result;
}

std::string formatDigits(double value, int digits, Unit unit) {
    if (unit == UNIT_HERTZ && fabs(value) >= 1000) {
        bool isMega = fabs(value) >= 1e6;
        value /= isMega ? 1e6 : 1e3;
        unit = isMega ? UNIT_MHERTZ : UNIT_KHERTZ;
    }
    int decimals = value != 0 ? std::clamp(digits - 1 - (int)floor(log10(fabs(value)) + 1e-9), 0, 12) : 0;
    char number[64];
    snprintf(number, sizeof(number), "%.*f", decimals, value);
    if (decimals > 0) {
        char *end = number + strlen(number);
        while (end[-1] == '0') {
            end--;
        }
        if (end[-1] == '.') {
            end--;
        }
        *end = 0;
    }
    return addUnit(number, unit);
}

// of a position on the logarithmic axis: 3 digits, or more if the resolution needs them
static std::string formatLogarithmic(double logarithm, double resolution, Unit unit) {
    int digits = std::clamp((int)ceil(-log10(std::max(resolution, 1e-9))) + 1, 3, 6);
    return formatDigits(pow(10, logarithm), digits, unit);
}

std::string formatPosition(const HorizontalAxis &axis, double position, double resolution) {
    if (axis.type == AXIS_LOGARITHMIC) {
        return formatLogarithmic(position, resolution, axis.unit);
    }
    int decimals = getTimeDecimals(resolution);
    if (axis.type == AXIS_VALUE) {
        return formatValue(position, axis.unit, decimals);
    }
    return formatElapsed(position, axis.length, decimals);
}

std::vector<TimeTick> getAxisTicks(const HorizontalAxis &axis, double from, double to, double step, double pixelsPerDivision) {
    static const double MIN_LABELS_DISTANCE = 60;
    // a label with more characters is too long for every line
    static const size_t MAX_LABEL_LENGTH = 9;

    std::vector<TimeTick> ticks;
    if (axis.type == AXIS_LOGARITHMIC) {
        double decadeWidth = pixelsPerDivision / step;
        // the lines in a decade, and the ones of them with a label
        bool hasAllLines = decadeWidth >= 3 * MIN_LABELS_DISTANCE;
        bool hasLines = decadeWidth >= MIN_LABELS_DISTANCE;
        bool hasLabels = decadeWidth >= 4 * MIN_LABELS_DISTANCE;
        int decadesPerLabel = (int)ceil(MIN_LABELS_DISTANCE / decadeWidth);
        for (int decade = (int)floor(from); decade < to; decade++) {
            for (int i = 1; i < 10; i++) {
                double position = decade + log10(i);
                bool isTwoOrFive = i == 2 || i == 5;
                bool hasLine = i == 1 || hasAllLines || (hasLines && isTwoOrFive);
                if (!hasLine || position < from - 1e-9 || position >= to) {
                    continue;
                }
                bool hasLabel = i == 1 ? decade % decadesPerLabel == 0 : hasLabels && isTwoOrFive;
                ticks.push_back({ position, hasLabel ? formatLogarithmic(position, 0.01, axis.unit) : "" });
            }
        }
        return ticks;
    }

    auto addTicks = [&](int stepsPerLabel) {
        bool isShort = true;
        for (int64_t i = (int64_t)ceil(from / step - 1e-9); (double)i * step < to; i++) {
            std::string label = i % stepsPerLabel == 0 ? formatPosition(axis, (double)i * step, step) : "";
            isShort = isShort && label.size() <= MAX_LABEL_LENGTH;
            ticks.push_back({ (double)i * step, label });
        }
        return isShort;
    };
    if (!addTicks(1)) {
        ticks.clear();
        addTicks(2);
    }
    return ticks;
}

////////////////////////////////////////////////////////////////////////////////

static const float MIN_DIV = 1e-6f;
static const float MAX_DIV = 1e9f;
// of the scale with the zero: the noise of a zero is not a signal
static const float MIN_DIV_WITH_ZERO = 1e-3f;
static const int MAX_DIGITS_DECIMALS = 4;

// the 1-2-5 step number i: 0 is 1, 1 is 2, 2 is 5, 3 is 10, -1 is 0.5, ...
static float getDivStep(int i) {
    static const double MANTISSAS[] = { 1, 2, 5 };
    int decade = (i >= 0 ? i : i - 2) / 3;
    return (float)(MANTISSAS[i - 3 * decade] * pow(10, decade));
}

// the number of the smallest step not less than the value
static int findDivStep(double value) {
    int i = 3 * (int)floor(log10(value));
    while (getDivStep(i) < value * (1 - 1e-5)) {
        i++;
    }
    return i;
}

ValueScale fitValueScale(float min, float max, int numDivs, bool withZero) {
    ValueScale scale;
    if (!isfinite(min) || !isfinite(max) || max < min || numDivs < 1) {
        return scale;
    }
    double minDiv = MIN_DIV;
    if (withZero) {
        min = fminf(min, 0);
        max = fmaxf(max, 0);
        if (min == max) {
            return scale;
        }
        minDiv = MIN_DIV_WITH_ZERO;
    }
    // not finer than the value can be told
    double range = std::max({ (double)max - min, fabs(max) * 2e-5, fabs(min) * 2e-5, minDiv * numDivs });
    // A little over the edge lines is still in the lane.
    const double margin = 2.0 / 3 * SCALE_MARGIN;
    for (int i = findDivStep(range / (numDivs + 2 * margin));; i++) {
        double div = getDivStep(i);
        double first = floor(min / div + margin);
        if (max <= (first + numDivs + margin) * div || div >= MAX_DIV) {
            scale.div = (float)div;
            scale.offset = (float)(first * div);
            return scale;
        }
    }
}

float stepDiv(float div, int steps) {
    if (!(div > 0)) {
        return 1;
    }
    int i = findDivStep(div);
    // a value between two steps goes to the next one
    if (steps > 0 && getDivStep(i) > div * (1 + 1e-5f)) {
        i--;
    }
    return std::clamp(getDivStep(i + steps), MIN_DIV, MAX_DIV);
}

float roundDiv(float div) {
    if (!(div > 0)) {
        return 1;
    }
    double unit = pow(10, floor(log10(div) + 1e-6)) / 2;
    return (float)(round(div / unit) * unit);
}

ValueScale getRangeScale(float min, float max, int numDivs) {
    ValueScale scale;
    double range = (double)max - min;
    if (!isfinite(range) || !(range > 0) || numDivs < 1) {
        return scale;
    }
    static const double TOLERANCE = 1e-4;
    double div = range / numDivs;
    double rounded = roundDiv((float)div);
    // at most a decimal more than the division
    double first = min / pow(10, floor(log10(rounded) + 1e-6)) * 10;
    if (fabs(div - rounded) <= TOLERANCE * rounded && fabs(first - round(first)) <= TOLERANCE * std::max(fabs(first), 1.0)) {
        scale.div = (float)rounded;
        scale.offset = min;
        return scale;
    }
    div = getDivStep(findDivStep(range / (numDivs + 1)));
    scale.div = (float)div;
    scale.offset = (float)(ceil(min / div - TOLERANCE) * div);
    return scale;
}

int getValueDecimals(const ValueScale &scale, int numDivs) {
    double largest = std::max({ fabs((double)scale.offset), fabs(scale.offset + (double)scale.div * numDivs), 1e-6 });
    int digits = std::min(4 - (int)floor(log10(largest) + 1e-6), MAX_DIGITS_DECIMALS);
    int divDecimals = (int)ceil(-log10(scale.div) - 1e-6) + 1;
    return std::clamp(std::max(digits, divDecimals), 0, 6);
}

static std::string addUnit(const char *number, Unit unit) {
    std::string text = number;
    const char *name = getUnitName(unit);
    if (*name) {
        text += " ";
        text += name;
    }
    return text;
}

std::string formatValue(double value, Unit unit, int decimals) {
    if (!isfinite(value)) {
        return "---";
    }
    char number[48];
    snprintf(number, sizeof(number), "%.*f", decimals, value);
    // not "-0.000"
    if (number[0] == '-' && strspn(number + 1, "0.") == strlen(number + 1)) {
        memmove(number, number + 1, strlen(number));
    }
    return addUnit(number, unit);
}

std::string formatLevel(double value, float div, Unit unit) {
    int decimals = std::clamp((int)ceil(-log10(div) - 1e-6), 0, 6);
    // an offset that is not a multiple of div can need more
    double power = pow(10, decimals);
    // (the value was a float)
    while (decimals < 6 && fabs(value * power - round(value * power)) > 1e-3 + fabs(value * power) * 1e-7) {
        decimals++;
        power *= 10;
    }
    return formatValue(value, unit, decimals);
}

std::vector<std::pair<float, std::string>> getLogarithmicLevels(float min, float max, int maxLevels, Unit unit) {
    std::vector<std::pair<float, std::string>> levels;
    auto add = [&](std::initializer_list<double> mantissas, int decadesPerLevel) {
        levels.clear();
        for (int decade = (int)floorf(min); decade <= max; decade++) {
            for (double mantissa : mantissas) {
                double level = decade + log10(mantissa);
                if (decade % decadesPerLevel == 0 && level >= min && level <= max) {
                    levels.push_back({ (float)level, formatLogarithmic(level, 0.01, unit) });
                }
            }
        }
        return (int)levels.size() <= maxLevels;
    };
    if (!add({ 1, 2, 5 }, 1)) {
        for (int decadesPerLevel = 1; !add({ 1 }, decadesPerLevel); decadesPerLevel++) {
        }
    }
    return levels;
}

std::string formatTotal(double value, Unit unit) {
    double largest = fabs(value);
    Unit smaller = UNIT_UNKNOWN;
    if (unit == UNIT_AMPER_HOUR) {
        smaller = UNIT_MILLI_AMPER_HOUR;
    } else if (unit == UNIT_WATT_HOUR) {
        smaller = UNIT_MILLI_WATT_HOUR;
    }
    if (smaller != UNIT_UNKNOWN && largest < 0.9995) {
        unit = smaller;
        value *= 1000;
        largest *= 1000;
    }
    int decimals = largest < 10 ? 3 : largest < 100 ? 2 : largest < 1000 ? 1 : 0;
    return formatValue(value, unit, decimals);
}

} // namespace history
} // namespace eez
