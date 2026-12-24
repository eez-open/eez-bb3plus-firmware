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

#include <bb3/analysis/measurements.h>

#include <algorithm>

namespace eez {
namespace analysis {

// A half of the range has a flat level if the signal is in its fullest bin at least FLAT_RATIO
// times as long as in a bin on average, and more than PEAK_RATIO times as long as in the
// outermost bin: the average of the samples of the bin and its neighbors.
static const int NUM_BINS = 256;
static const double FLAT_RATIO = 4;
static const double PEAK_RATIO = 2;
// If the levels of the two halves are closer than this part of the range, both are the noise
// around one level in the middle, from which the signal goes up and down (the current of a
// rectifier): the top and the base are then the max and the min.
static const double MIN_AMPLITUDE = 0.2;

// The time of the signal in each bin, in samples: between two samples it is a straight line.
// The samples alone are not enough: with e.g. 20 samples in each period a sine has only 10
// values, and each of them looks like a flat level.
class Histogram {
public:
    Histogram(double min, double max) : m_min(min), m_scale(NUM_BINS / (max - min)) {
    }

    void add(const float *values, size_t count) {
        // the sample before, in bins; NAN at the start and after a gap
        double previous = NAN;
        for (size_t i = 0; i < count; i++) {
            if (isnan(values[i])) {
                previous = NAN;
                continue;
            }
            double position = (values[i] - m_min) * m_scale;
            int bin = getBin(position);
            m_counts[bin]++;
            m_sums[bin] += values[i];
            if (!isnan(previous)) {
                addLine(std::min(previous, position), std::max(previous, position));
            }
            previous = position;
        }
        double time = 0;
        for (int i = 0; i < NUM_BINS; i++) {
            time += m_crossed[i];
            m_times[i] += time;
        }
    }

    // The level of the bins from <= bin < to, extreme (the max or the min) if there is no
    // flat one or the signal is about as long in the outermost bin: a sine is the longest
    // time at its peaks, and a flat level there is the extreme value anyway.
    double getLevel(int from, int to, int outermost, double extreme) const {
        int mode = from;
        double total = 0;
        for (int i = from; i < to; i++) {
            total += m_times[i];
            if (m_times[i] > m_times[mode]) {
                mode = i;
            }
        }
        if (m_times[mode] <= PEAK_RATIO * m_times[outermost] || m_times[mode] < FLAT_RATIO * total / (to - from)) {
            return extreme;
        }
        double count = 0;
        double sum = 0;
        for (int i = std::max(from, mode - 1); i <= std::min(to - 1, mode + 1); i++) {
            count += m_counts[i];
            sum += m_sums[i];
        }
        return count > 0 ? sum / count : extreme;
    }

private:
    double m_min;
    double m_scale;
    double m_counts[NUM_BINS] = {};
    double m_sums[NUM_BINS] = {};
    double m_times[NUM_BINS] = {};
    // the time in the bins that a line crosses completely, as the difference to the bin before
    double m_crossed[NUM_BINS + 1] = {};

    static int getBin(double position) {
        return std::min((int)position, NUM_BINS - 1);
    }

    void addLine(double low, double high) {
        int lowBin = getBin(low);
        int highBin = getBin(high);
        if (lowBin == highBin) {
            m_times[lowBin]++;
            return;
        }
        double time = 1 / (high - low);
        m_times[lowBin] += (lowBin + 1 - low) * time;
        m_times[highBin] += (high - highBin) * time;
        m_crossed[lowBin + 1] += time;
        m_crossed[highBin] -= time;
    }
};

struct TimeSum {
    double sum = 0;
    size_t count = 0;

    void add(double time) {
        sum += time;
        count++;
    }
    double getMean() const {
        return count > 0 ? sum / count : NAN;
    }
};

// where the line from the sample before (number - 1) to the value (number) crosses the
// level, a fractional sample number
static double getCrossing(size_t number, double previous, double value, double level) {
    return (double)number - 1 + (level - previous) / (value - previous);
}

// The times between the edges, in samples.
struct Edges {
    TimeSum periods;
    TimeSum rises;
    TimeSum falls;
    TimeSum positives;
    TimeSum negatives;

    void scan(const float *values, size_t count, double low, double middle, double high) {
        // The zone of the sample before: 0 below low, 1 below middle, 2 up to high, 3 above
        // it; -1 not known. Only a sample in another zone crosses a level.
        int zone = -1;
        // -1 below low last, 1 above high last, 0 neither yet
        int state = 0;
        double previous = NAN;
        // the last crossings: low and middle upwards, high and middle downwards
        double lowUp = NAN;
        double middleUp = NAN;
        double highDown = NAN;
        double middleDown = NAN;
        // the middle of the last edges
        double lastRising = NAN;
        double lastFalling = NAN;

        for (size_t i = 0; i < count; i++) {
            double value = values[i];
            if (isnan(value)) {
                zone = -1;
                state = 0;
                lastRising = NAN;
                lastFalling = NAN;
                continue;
            }
            int newZone = value < low ? 0 : value < middle ? 1 : value > high ? 3 : 2;
            if (newZone != zone) {
                if (zone >= 0 && newZone > zone) {
                    if (zone == 0) {
                        lowUp = getCrossing(i, previous, value, low);
                    }
                    if (zone <= 1 && newZone >= 2) {
                        middleUp = getCrossing(i, previous, value, middle);
                    }
                    if (newZone == 3 && state == -1) {
                        rises.add(getCrossing(i, previous, value, high) - lowUp);
                        if (!isnan(lastRising)) {
                            periods.add(middleUp - lastRising);
                        }
                        if (!isnan(lastFalling)) {
                            negatives.add(middleUp - lastFalling);
                        }
                        lastRising = middleUp;
                    }
                } else if (zone >= 0) {
                    if (zone == 3) {
                        highDown = getCrossing(i, previous, value, high);
                    }
                    if (zone >= 2 && newZone <= 1) {
                        middleDown = getCrossing(i, previous, value, middle);
                    }
                    if (newZone == 0 && state == 1) {
                        falls.add(getCrossing(i, previous, value, low) - highDown);
                        if (!isnan(lastRising)) {
                            positives.add(middleDown - lastRising);
                        }
                        lastFalling = middleDown;
                    }
                }
                if (newZone == 3) {
                    state = 1;
                } else if (newZone == 0) {
                    state = -1;
                }
                zone = newZone;
            }
            previous = value;
        }
    }
};

bool measure(const float *values, size_t count, double period, Measurements &measurements) {
    Measurements m;

    double min = INFINITY;
    double max = -INFINITY;
    for (size_t i = 0; i < count; i++) {
        // (false for a NAN)
        if (values[i] < min) {
            min = values[i];
        }
        if (values[i] > max) {
            max = values[i];
        }
    }
    if (min > max) {
        measurements = m;
        return false;
    }
    m.min = min;
    m.max = max;

    // of the values minus shift: fewer digits are lost for a small ripple on a large value
    double shift = (min + max) / 2;
    double sum = 0;
    double sumOfSquares = 0;
    for (size_t i = 0; i < count; i++) {
        if (!isnan(values[i])) {
            double value = values[i] - shift;
            m.count++;
            sum += value;
            sumOfSquares += value * value;
        }
    }
    double mean = sum / m.count;
    double meanOfSquares = sumOfSquares / m.count;
    m.mean = shift + mean;
    m.rms = sqrt(std::max(0.0, meanOfSquares + 2 * shift * mean + shift * shift));
    m.acRms = sqrt(std::max(0.0, meanOfSquares - mean * mean));

    if (min == max) {
        m.top = max;
        m.base = min;
        m.amplitude = 0;
        measurements = m;
        return true;
    }

    Histogram histogram(min, max);
    histogram.add(values, count);
    m.top = histogram.getLevel(NUM_BINS / 2, NUM_BINS, NUM_BINS - 1, max);
    m.base = histogram.getLevel(0, NUM_BINS / 2, 0, min);
    if (m.top - m.base < MIN_AMPLITUDE * (max - min)) {
        m.top = max;
        m.base = min;
    }
    m.amplitude = m.top - m.base;
    m.overshoot = (max - m.top) / m.amplitude * 100;
    m.undershoot = (m.base - min) / m.amplitude * 100;

    Edges edges;
    edges.scan(values, count, m.base + m.amplitude * EDGE_LOW, m.base + m.amplitude * EDGE_MIDDLE, m.base + m.amplitude * EDGE_HIGH);
    m.period = edges.periods.getMean() * period;
    m.frequency = 1 / m.period;
    m.riseTime = edges.rises.getMean() * period;
    m.fallTime = edges.falls.getMean() * period;
    m.positiveWidth = edges.positives.getMean() * period;
    m.negativeWidth = edges.negatives.getMean() * period;
    m.positiveDuty = m.positiveWidth / m.period * 100;
    m.negativeDuty = m.negativeWidth / m.period * 100;
    measurements = m;
    return true;
}

} // namespace analysis
} // namespace eez
