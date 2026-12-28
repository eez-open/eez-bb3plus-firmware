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

#include <bb3/analysis/analysis_axes.h>

#include <stdio.h>
#include <string.h>

#include <algorithm>

#include <bb3/history/chart_axes.h>

namespace eez {
namespace analysis {

// between two labels
static const int MIN_TICK_DISTANCE = 72;
static const int MIN_LEVEL_DISTANCE = 36;
static const int MIN_HARMONIC_DISTANCE = 32;

// dB
static const float ROOM_ABOVE = 8;
static const float ROOM_BELOW = 10;
static const float MIN_DECIBELS = 40;
static const float MAX_DECIBELS = 160;

// the bins the noise floor is made of
static const size_t MAX_FLOOR_BINS = 2048;

// the linear scale ends so much above the highest value
static const float LINEAR_MARGIN = 0.12f;

////////////////////////////////////////////////////////////////////////////////

void AxisRange::set(double newMin, double newMax, double newMinSpan, double newFrom, double newTo) {
    min = newMin;
    max = std::max(newMax, newMin + 1e-9);
    minSpan = std::min(newMinSpan, max - min);
    double span = std::clamp(newTo - newFrom, minSpan, max - min);
    from = std::max(std::min(newFrom, max - span), min);
    to = from + span;
}

void AxisRange::moveTo(double newFrom) {
    set(min, max, minSpan, newFrom, newFrom + (to - from));
}

void AxisRange::zoom(double factor, double anchor) {
    setSpan((to - from) * factor, anchor, (anchor - from) / (to - from));
}

void AxisRange::setSpan(double span, double position, double part) {
    span = std::clamp(span, minSpan, max - min);
    double newFrom = position - part * span;
    set(min, max, minSpan, newFrom, newFrom + span);
}

bool AxisRange::canZoomIn() const {
    return to - from > minSpan * (1 + 1e-6);
}

bool AxisRange::canZoomOut() const {
    return to - from < (max - min) * (1 - 1e-6);
}

////////////////////////////////////////////////////////////////////////////////

// the 1-2-5 step that is not shorter
static double findStep(double value) {
    double power = pow(10, floor(log10(value) + 1e-9));
    for (double mantissa : { 1, 2, 5 }) {
        if (mantissa * power >= value * (1 - 1e-6)) {
            return mantissa * power;
        }
    }
    return 10 * power;
}

static int getDecimals(double step) {
    return std::clamp((int)ceil(-log10(step) - 1e-6), 0, 9);
}

static std::string formatNumber(double value, int decimals) {
    char text[64];
    snprintf(text, sizeof(text), "%.*f", decimals, value);
    // not "-0.0"
    return text[0] == '-' && strspn(text + 1, "0.") == strlen(text + 1) ? text + 1 : text;
}

// The multiples of the step in the range.
template <typename Format>
static std::vector<Tick> makeTicks(double from, double to, double step, Format format) {
    std::vector<Tick> ticks;
    // (+ 0: not -0)
    for (double i = ceil(from / step - 1e-6) + 0.0; i * step <= to + 1e-6 * step; i++) {
        ticks.push_back({ i * step, format(i * step) });
    }
    return ticks;
}

std::string formatTimeFromStart(double seconds, double resolution, double longest) {
    if (longest >= 60) {
        history::HorizontalAxis axis;
        axis.type = history::AXIS_ELAPSED;
        axis.length = longest;
        return history::formatPosition(axis, seconds, resolution);
    }
    double factor = longest >= 1 ? 1 : longest >= 1e-3 ? 1e3 : 1e6;
    const char *name = factor == 1 ? " s" : factor == 1e3 ? " ms" : " us";
    return formatNumber(seconds * factor, getDecimals(resolution * factor)) + name;
}

std::vector<Tick> getTimeTicks(const AxisRange &range, int width) {
    double span = range.to - range.from;
    double minStep = span * MIN_TICK_DISTANCE / width;
    double step = findStep(minStep);
    if (step > 10) {
        // round parts of a minute, an hour and a day
        const auto &steps = history::getAxisSteps(history::AXIS_ELAPSED);
        step = steps[history::findLongerStep(steps, minStep)];
    }
    return makeTicks(range.from, range.to, step, [&](double seconds) { return formatTimeFromStart(seconds, step, range.to); });
}

static std::string formatFrequencyLabel(double frequency) {
    return history::formatDigits(frequency, 6, UNIT_HERTZ);
}

std::vector<Tick> getFrequencyTicks(const AxisRange &range, bool isLogarithmic, int width) {
    double span = range.to - range.from;
    if (!isLogarithmic) {
        return makeTicks(range.from, range.to, findStep(span * MIN_TICK_DISTANCE / width), formatFrequencyLabel);
    }
    if (span < 1) {
        // The lines are the nearest to each other at the end.
        double end = pow(10, range.to);
        double step = findStep(end * (1 - pow(10, -span * MIN_TICK_DISTANCE / width)));
        auto ticks = makeTicks(pow(10, range.from), end, step, formatFrequencyLabel);
        for (auto &tick : ticks) {
            tick.position = log10(tick.position);
        }
        return ticks;
    }
    history::HorizontalAxis axis;
    axis.type = history::AXIS_LOGARITHMIC;
    axis.unit = UNIT_HERTZ;
    std::vector<Tick> ticks;
    for (const auto &tick : history::getAxisTicks(axis, range.from, range.to, 1, width / span)) {
        ticks.push_back({ tick.time, tick.label });
    }
    return ticks;
}

std::vector<Tick> getHarmonicTicks(const AxisRange &range, int width) {
    double step = std::max(findStep((range.to - range.from) * MIN_HARMONIC_DISTANCE / width), 1.0);
    return makeTicks(range.from, range.to, step, [](double number) { return formatNumber(number, 0); });
}

////////////////////////////////////////////////////////////////////////////////

LevelScale makeDecibelScale(float highest, float noiseFloor, int height) {
    LevelScale scale;
    if (highest <= NO_DECIBELS) {
        // only zeros
        highest = 0;
        noiseFloor = -100;
    }
    scale.max = ceilf((highest + ROOM_ABOVE) / 10) * 10;
    scale.min = std::clamp(floorf((noiseFloor - ROOM_BELOW) / 10) * 10, scale.max - MAX_DECIBELS, scale.max - MIN_DECIBELS);
    float step = 10;
    for (float longer : { 20.0f, 50.0f }) {
        if (step / (scale.max - scale.min) * height < MIN_LEVEL_DISTANCE) {
            step = longer;
        }
    }
    for (float level = ceilf(scale.min / step) * step; level <= scale.max; level += step) {
        scale.levels.push_back({ level, formatNumber(level, 0) + " dB" });
    }
    return scale;
}

LevelScale makeLinearScale(float highest, int height, Unit unit) {
    LevelScale scale;
    scale.max = highest > 0 ? highest * (1 + LINEAR_MARGIN) : 1;
    double step = findStep(scale.max * MIN_LEVEL_DISTANCE / std::max(height, 1));
    for (double level = 0; level <= scale.max; level += step) {
        scale.levels.push_back({ (float)level, history::formatLevel(level, (float)step, unit) });
    }
    return scale;
}

float getNoiseFloor(const std::vector<float> &rms) {
    std::vector<float> values;
    size_t step = std::max(rms.size() / MAX_FLOOR_BINS, (size_t)1);
    for (size_t i = 1; i < rms.size(); i += step) {
        values.push_back(rms[i]);
    }
    if (values.empty()) {
        return 0;
    }
    auto middle = values.begin() + values.size() / 2;
    std::nth_element(values.begin(), middle, values.end());
    return *middle;
}

size_t findHighestBin(const SpectrumResult &result, double from, double to) {
    if (result.rms.size() < 2) {
        return 0;
    }
    double last = (double)(result.rms.size() - 1);
    size_t first = (size_t)std::clamp(ceil(from / result.binWidth), 1.0, last);
    size_t end = (size_t)std::clamp(floor(to / result.binWidth), 0.0, last) + 1;
    if (first >= end) {
        return (size_t)std::clamp(round((from + to) / 2 / result.binWidth), 1.0, last);
    }
    return std::max_element(result.rms.begin() + first, result.rms.begin() + end) - result.rms.begin();
}

////////////////////////////////////////////////////////////////////////////////

static const char *const NO_VALUE = "---";

int getMeasuredDecimals(double largest) {
    return largest > 0 ? std::clamp(4 - (int)floor(log10(largest) + 1e-9), 0, 4) : 4;
}

std::string formatMeasured(double value, Unit unit, int decimals) {
    static const int DIGITS = 3;
    static const int MAX_DECIMALS = 6;
    if (value != 0 && isfinite(value)) {
        int needed = DIGITS - 1 - (int)floor(log10(fabs(value)) + 1e-9);
        decimals = std::max(decimals, std::min(needed, MAX_DECIMALS));
    }
    return history::formatValue(value, unit, decimals);
}

// what is rounded to 1000 is a kilo
static double roundUp(double value, int digits) {
    return fabs(value) * (1 + 0.5 * pow(10, -digits));
}

// so many digits, also the zeros at the end
static std::string formatDigits(double value, int digits, const char *unit) {
    int decimals = value != 0 ? std::clamp(digits - 1 - (int)floor(log10(roundUp(value, digits)) + 1e-9), 0, 9) : digits - 1;
    return formatNumber(value, decimals) + " " + unit;
}

std::string formatFrequency(double frequency) {
    static const int DIGITS = 5;
    if (!isfinite(frequency)) {
        return NO_VALUE;
    }
    double value = roundUp(frequency, DIGITS);
    return value >= 1e6 ? formatDigits(frequency / 1e6, DIGITS, "MHz") :
        value >= 1e3 ? formatDigits(frequency / 1e3, DIGITS, "kHz") : formatDigits(frequency, DIGITS, "Hz");
}

std::string formatInterval(double seconds) {
    static const int DIGITS = 4;
    if (!isfinite(seconds)) {
        return NO_VALUE;
    }
    double value = roundUp(seconds, DIGITS);
    if (value >= 60) {
        return history::formatDuration(seconds);
    }
    return value >= 1 ? formatDigits(seconds, DIGITS, "s") :
        value >= 1e-3 ? formatDigits(seconds * 1e3, DIGITS, "ms") : formatDigits(seconds * 1e6, DIGITS, "us");
}

std::string formatEdgeTime(double seconds, double period) {
    static const double MIN_SAMPLES = 2;
    return seconds < MIN_SAMPLES * period ? "< " + formatInterval(MIN_SAMPLES * period) : formatInterval(seconds);
}

std::string formatPercent(double percent, int decimals) {
    return isfinite(percent) ? formatNumber(percent, decimals) + " %" : NO_VALUE;
}

std::string formatDecibels(float decibels) {
    static const float LOWEST_DECIBELS = -200;
    return decibels <= NO_DECIBELS ? NO_VALUE :
        decibels < LOWEST_DECIBELS ? "< " + formatNumber(LOWEST_DECIBELS, 0) : formatNumber(decibels, 1);
}

std::string formatSampleRate(double samplesPerSecond) {
    char text[48];
    bool isKilo = samplesPerSecond >= 999.95;
    snprintf(text, sizeof(text), "%.4g %s", isKilo ? samplesPerSecond / 1000 : samplesPerSecond, isKilo ? "kSPS" : "SPS");
    return text;
}

std::string formatCount(uint64_t count) {
    std::string text = std::to_string(count);
    for (int i = (int)text.size() - 3; i > 0; i -= 3) {
        text.insert(i, " ");
    }
    return text;
}

std::vector<std::string> wrapText(const std::string &text, size_t maxLength) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < text.size()) {
        size_t length = text.size() - start;
        if (length > maxLength) {
            size_t space = text.rfind(' ', start + maxLength);
            length = space != std::string::npos && space > start ? space - start : maxLength;
        }
        lines.push_back(text.substr(start, length));
        start += length;
        while (start < text.size() && text[start] == ' ') {
            start++;
        }
    }
    return lines;
}

} // namespace analysis
} // namespace eez
