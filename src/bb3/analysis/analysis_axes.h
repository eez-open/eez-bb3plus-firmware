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

/* The axes of the analysis page: the part of an axis that is shown, the grid lines with their
labels, the scales of the values, and the texts of the results. */

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#include <eez/core/unit.h>

#include <bb3/analysis/spectrum.h>

namespace eez {
namespace analysis {

// The part of the horizontal axis that is shown.
struct AxisRange {
    double min = 0;
    double max = 1;
    // of the closest zoom
    double minSpan = 1;

    double from = 0;
    double to = 1;

    // from - to is limited to the axis
    void set(double newMin, double newMax, double newMinSpan, double newFrom, double newTo);
    void moveTo(double newFrom);
    // The span times the factor, the anchor stays where it is.
    void zoom(double factor, double anchor);
    // So long a part of the axis, with the position at this part of it (0: from, 1: to).
    void setSpan(double span, double position, double part);
    bool canZoomIn() const;
    bool canZoomOut() const;

    double getX(double position, int width) const {
        return (position - from) / (to - from) * width;
    }
    double getPosition(double x, int width) const {
        return from + x / width * (to - from);
    }
};

struct Tick {
    double position;
    // can be empty
    std::string label;
};

// seconds from the first sample: "0.5 s", "20 ms", "1:05"
std::vector<Tick> getTimeTicks(const AxisRange &range, int width);
// Hz, or on the logarithmic axis their decimal logarithms
std::vector<Tick> getFrequencyTicks(const AxisRange &range, bool isLogarithmic, int width);
// the numbers of the harmonics
std::vector<Tick> getHarmonicTicks(const AxisRange &range, int width);

// The vertical axis, height is in pixels.
struct LevelScale {
    float min = 0;
    float max = 1;
    std::vector<std::pair<float, std::string>> levels;
};

static const float NO_DECIBELS = -400;
inline float getDecibels(double value, double reference) {
    return value > 0 && reference > 0 ? (float)(20 * log10(value / reference)) : NO_DECIBELS;
}
// of the first one
inline float getHarmonicDecibels(const Harmonic &harmonic) {
    return getDecibels(harmonic.percent, 100);
}
// From above the highest value to below the noise floor, with room for the number of a
// harmonic over the highest value.
LevelScale makeDecibelScale(float highest, float noiseFloor, int height);
// from zero to above the highest value
LevelScale makeLinearScale(float highest, int height, Unit unit);

// the median of the bins, without the DC
float getNoiseFloor(const std::vector<float> &rms);
// The highest bin with a frequency from - to, or the nearest one to the middle if there is
// none. Without the DC. 0: there are no bins.
size_t findHighestBin(const SpectrumResult &result, double from, double to);

////////////////////////////////////////////////////////////////////////////////
// The texts

// "---" for a NAN
// With the decimals, and with more of them (at most 6) if it is so small: three digits.
std::string formatMeasured(double value, Unit unit, int decimals);
// the decimals of the values up to the largest one: five digits, at most four decimals
int getMeasuredDecimals(double largest);
// "50.020 Hz", "1.2500 kHz"
std::string formatFrequency(double frequency);
// "6.910 ms", "125.0 us"
std::string formatInterval(double seconds);
// Of a rise or a fall. The one between two samples is shorter than what is measured: "< 2.000 ms".
std::string formatEdgeTime(double seconds, double period);
// The time from the first sample, for steps of the resolution, in the unit for the longest one:
// "20.5 ms", "1.250 s", "1:05".
std::string formatTimeFromStart(double seconds, double resolution, double longest);
std::string formatPercent(double percent, int decimals);
// "-41.5", "< -200": less is only the rounding of the computation
std::string formatDecibels(float decibels);
// "16 kSPS", "100 SPS"
std::string formatSampleRate(double samplesPerSecond);
// "262 144"
std::string formatCount(uint64_t count);
// in lines of at most so many characters
std::vector<std::string> wrapText(const std::string &text, size_t maxLength);

} // namespace analysis
} // namespace eez
