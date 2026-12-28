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

// The axes and the texts of the analysis page (src/bb3/analysis/analysis_axes.h) and what
// it draws of many samples (envelope.h).

#include <math.h>

#include <string>
#include <vector>

#include <bb3/analysis/analysis_axes.h>
#include <bb3/analysis/envelope.h>

#include "test.h"

using namespace eez;
using namespace eez::analysis;

#define CHECK_TEXT(a, b)                                                                                    \
    do {                                                                                                    \
        std::string a_ = (a);                                                                               \
        if (a_ != (b)) {                                                                                    \
            testFail(__FILE__, __LINE__, "%s: \"%s\" is not \"%s\"", #a, a_.c_str(), std::string(b).c_str()); \
        }                                                                                                   \
    } while (0)

static bool isNear(double a, double b) {
    return fabs(a - b) <= 1e-6 * fmax(1, fabs(b));
}

static AxisRange makeRange(double from, double to) {
    AxisRange range;
    range.set(from, to, (to - from) / 1000, from, to);
    return range;
}

template <typename T>
static std::string join(const std::vector<T> &items) {
    std::string text;
    for (const auto &item : items) {
        text += (text.empty() ? "" : "|") + item;
    }
    return text;
}

static std::string getLabels(const std::vector<Tick> &ticks) {
    std::vector<std::string> labels;
    for (const auto &tick : ticks) {
        labels.push_back(tick.label);
    }
    return join(labels);
}

static std::string getLabels(const LevelScale &scale) {
    std::vector<std::string> labels;
    for (const auto &level : scale.levels) {
        labels.push_back(level.second);
    }
    return join(labels);
}

TEST(analysis_axis_range) {
    AxisRange range;
    range.set(0, 100, 5, 20, 60);
    CHECK(range.canZoomIn() && range.canZoomOut());
    CHECK(isNear(range.getX(40, 200), 100));
    CHECK(isNear(range.getPosition(100, 200), 40));

    // the anchor stays
    range.zoom(0.5, 30);
    CHECK(isNear(range.from, 25) && isNear(range.to, 45));
    range.zoom(2, 30);
    CHECK(isNear(range.from, 20) && isNear(range.to, 60));

    // the limits
    range.moveTo(90);
    CHECK(isNear(range.from, 60) && isNear(range.to, 100));
    range.moveTo(-3);
    CHECK(isNear(range.from, 0) && isNear(range.to, 40));
    range.zoom(0.01, 20);
    CHECK(isNear(range.to - range.from, 5) && !range.canZoomIn());
    range.zoom(1000, 20);
    CHECK(isNear(range.from, 0) && isNear(range.to, 100) && !range.canZoomOut());

    // a position to a part of the axis, as with two fingers
    range.set(0, 100, 5, 20, 60);
    range.setSpan(20, 30, 0.25);
    CHECK(isNear(range.from, 25) && isNear(range.to, 45));
    range.setSpan(20, 30, 0.75);
    CHECK(isNear(range.from, 15) && isNear(range.to, 35));
    // the limits
    range.setSpan(1, 30, 0.5);
    CHECK(isNear(range.from, 27.5) && isNear(range.to, 32.5));
    range.setSpan(40, 10, 0.5);
    CHECK(isNear(range.from, 0) && isNear(range.to, 40));
    range.setSpan(300, 10, 0.5);
    CHECK(isNear(range.from, 0) && isNear(range.to, 100));

    // the closest zoom is not wider than the axis
    range.set(0, 1, 5, 0, 1);
    CHECK(!range.canZoomIn() && !range.canZoomOut());
}

TEST(analysis_time_ticks) {
    CHECK_TEXT(getLabels(getTimeTicks(makeRange(0, 0.05), 520)), "0 ms|10 ms|20 ms|30 ms|40 ms|50 ms");
    CHECK_TEXT(getLabels(getTimeTicks(makeRange(0, 0.0004), 520)), "0 us|100 us|200 us|300 us|400 us");
    CHECK_TEXT(getLabels(getTimeTicks(makeRange(0.9, 1.1), 520)), "0.90 s|0.95 s|1.00 s|1.05 s|1.10 s");
    CHECK_TEXT(getLabels(getTimeTicks(makeRange(0, 100), 520)), "0:00|0:30|1:00|1:30");
    auto ticks = getTimeTicks(makeRange(0.013, 0.05), 520);
    CHECK(!ticks.empty() && isNear(ticks[0].position, 0.02));

    CHECK_TEXT(formatTimeFromStart(0.0205, 1e-4, 0.05), "20.5 ms");
    CHECK_TEXT(formatTimeFromStart(0, 1e-4, 0.05), "0.0 ms");
    CHECK_TEXT(formatTimeFromStart(1.25, 1e-3, 5), "1.250 s");
    CHECK_TEXT(formatTimeFromStart(65.5, 0.1, 100), "1:05.5");
}

TEST(analysis_frequency_ticks) {
    CHECK_TEXT(getLabels(getFrequencyTicks(makeRange(0, 2025), false, 520)), "0 Hz|500 Hz|1 kHz|1.5 kHz|2 kHz");
    CHECK_TEXT(getLabels(getFrequencyTicks(makeRange(148, 153), false, 520)), "148 Hz|149 Hz|150 Hz|151 Hz|152 Hz|153 Hz");
    // decades
    auto ticks = getFrequencyTicks(makeRange(1, 4), true, 520);
    std::string labels = getLabels(ticks);
    CHECK(labels.find("10 Hz") != std::string::npos && labels.find("1 kHz") != std::string::npos);
    // less than a decade: from 100 Hz to 200 Hz
    ticks = getFrequencyTicks(makeRange(2, log10(200)), true, 520);
    CHECK(ticks.size() >= 3 && ticks.size() <= 7);
    CHECK(isNear(ticks[0].position, 2));
    CHECK_TEXT(ticks[0].label, "100 Hz");
    for (size_t i = 1; i < ticks.size(); i++) {
        CHECK((ticks[i].position - ticks[i - 1].position) / log10(2) * 520 > 50);
    }
    CHECK_TEXT(getLabels(getHarmonicTicks(makeRange(1.5, 40.5), 520)), "5|10|15|20|25|30|35|40");
    CHECK_TEXT(getLabels(getHarmonicTicks(makeRange(1.5, 5.5), 520)), "2|3|4|5");
}

TEST(analysis_level_scales) {
    LevelScale scale = makeDecibelScale(0, -105, 376);
    CHECK(isNear(scale.max, 10) && isNear(scale.min, -120));
    CHECK_TEXT(getLabels(scale), "-120 dB|-100 dB|-80 dB|-60 dB|-40 dB|-20 dB|0 dB");
    // at least 40 dB and at most 160 dB
    scale = makeDecibelScale(-3, -5, 376);
    CHECK(isNear(scale.max, 10) && isNear(scale.min, -30));
    scale = makeDecibelScale(0, NO_DECIBELS, 376);
    CHECK(isNear(scale.max, 10) && isNear(scale.min, -150));
    // only zeros
    scale = makeDecibelScale(NO_DECIBELS, NO_DECIBELS, 376);
    CHECK(scale.max > scale.min && isfinite(scale.min));

    scale = makeLinearScale(3.84f, 376, UNIT_PERCENT);
    CHECK(scale.max > 3.84f && scale.max < 4.6f);
    CHECK_TEXT(getLabels(scale), "0.0 %|0.5 %|1.0 %|1.5 %|2.0 %|2.5 %|3.0 %|3.5 %|4.0 %");
    scale = makeLinearScale(0, 376, UNIT_VOLT);
    CHECK(scale.max > 0 && !scale.levels.empty());
}

TEST(analysis_highest_bin) {
    SpectrumResult result;
    result.binWidth = 2;
    result.rms = { 100, 1, 2, 7, 3, 1, 5, 1 };
    CHECK_EQ(findHighestBin(result, 1, 9), 3u);
    CHECK_EQ(findHighestBin(result, 9, 100), 6u);
    // between two bins
    CHECK_EQ(findHighestBin(result, 7.1, 7.9), 4u);
    CHECK_EQ(findHighestBin(result, -5, 0), 1u);
    CHECK(isNear(getNoiseFloor(result.rms), 2));
    CHECK_EQ(findHighestBin(SpectrumResult(), 1, 9), 0u);
    CHECK(isNear(getNoiseFloor({}), 0));
}

TEST(analysis_texts) {
    CHECK_EQ(getMeasuredDecimals(5), 4);
    CHECK_EQ(getMeasuredDecimals(230), 2);
    CHECK_EQ(getMeasuredDecimals(0), 4);
    CHECK_TEXT(formatMeasured(5.00012, UNIT_VOLT, 4), "5.0001 V");
    // small ones get more decimals
    CHECK_TEXT(formatMeasured(0.000123, UNIT_VOLT, 4), "0.000123 V");
    CHECK_TEXT(formatMeasured(1e-9, UNIT_VOLT, 4), "0.000000 V");
    CHECK_TEXT(formatMeasured(0, UNIT_VOLT, 4), "0.0000 V");
    CHECK_TEXT(formatMeasured(NAN, UNIT_VOLT, 4), "---");

    CHECK_TEXT(formatFrequency(50.02), "50.020 Hz");
    CHECK_TEXT(formatFrequency(1250), "1.2500 kHz");
    CHECK_TEXT(formatFrequency(999.999), "1.0000 kHz");
    CHECK_TEXT(formatFrequency(NAN), "---");
    CHECK_TEXT(formatInterval(0.00691), "6.910 ms");
    CHECK_TEXT(formatInterval(0.01999), "19.99 ms");
    CHECK_TEXT(formatInterval(0.000125), "125.0 us");
    CHECK_TEXT(formatInterval(2), "2.000 s");
    CHECK_TEXT(formatInterval(NAN), "---");
    CHECK_TEXT(formatPercent(4.744, 2), "4.74 %");
    CHECK_TEXT(formatPercent(NAN, 2), "---");
    CHECK_TEXT(formatDecibels(-41.52f), "-41.5");
    CHECK_TEXT(formatDecibels(-0.01f), "0.0");
    CHECK_TEXT(formatDecibels(-297.7f), "< -200");
    CHECK_TEXT(formatDecibels(getDecibels(0, 1)), "---");
    CHECK_TEXT(formatSampleRate(16000), "16 kSPS");
    CHECK_TEXT(formatSampleRate(100), "100 SPS");
    CHECK_TEXT(formatSampleRate(1953.125), "1.953 kSPS");
    CHECK_TEXT(formatCount(999), "999");
    CHECK_TEXT(formatCount(16000), "16 000");
    CHECK_TEXT(formatCount(1048576), "1 048 576");

    CHECK_TEXT(join(wrapText("Less than one period of the fundamental", 20)), "Less than one period|of the fundamental");
    CHECK_TEXT(join(wrapText("abcdefgh ij", 4)), "abcd|efgh|ij");
    CHECK(wrapText("", 10).empty());
}

TEST(analysis_envelope) {
    std::vector<float> values;
    for (int i = 0; i < 1000; i++) {
        values.push_back((float)((i * 7919) % 1000));
    }
    Envelope envelope(values.data(), values.size());
    for (size_t first : { 0, 1, 63, 64, 65, 500, 999 }) {
        for (size_t end : { 1, 64, 65, 127, 128, 129, 700, 1000, 2000 }) {
            if (first >= std::min(end, values.size())) {
                continue;
            }
            float min = INFINITY;
            float max = -INFINITY;
            double total = 0;
            size_t last = std::min(end, values.size());
            for (size_t i = first; i < last; i++) {
                min = fminf(min, values[i]);
                max = fmaxf(max, values[i]);
                total += values[i];
            }
            Envelope::Part part = envelope.getPart(first, end);
            CHECK(part.min == min && part.max == max);
            CHECK(isNear(part.mean, total / (double)(last - first)));
        }
    }
}
