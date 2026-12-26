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

// The time of the signal in each bin: between two samples it is a straight line.
// The samples alone are not enough: with e.g. 20 samples in each period a sine has only 10
// values, and each of them looks like a flat level.
class Histogram {
public:
    Histogram(double min, double max) : m_min(min), m_scale(NUM_BINS / (max - min)) {
    }

    void add(const SampleBlock &block) {
        // the sample before, in bins; NAN at the start and after a gap
        double previous = block.isAfterGap ? NAN : m_previous;
        for (size_t i = 0; i < block.count; i++) {
            float value = block.values[i];
            if (isnan(value)) {
                previous = NAN;
                continue;
            }
            double position = (value - m_min) * m_scale;
            int bin = getBin(position);
            m_counts[bin] += block.period;
            m_sums[bin] += value * block.period;
            if (!isnan(previous)) {
                addLine(std::min(previous, position), std::max(previous, position), block.period);
            }
            previous = position;
        }
        m_previous = previous;
    }

    // after the last add
    void finish() {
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
    double m_previous = NAN;
    // the time of the samples and their sum in each bin, and the time of the signal
    double m_counts[NUM_BINS] = {};
    double m_sums[NUM_BINS] = {};
    double m_times[NUM_BINS] = {};
    // the time in the bins that a line crosses completely, as the difference to the bin before
    double m_crossed[NUM_BINS + 1] = {};

    static int getBin(double position) {
        return (int)std::clamp(position, 0.0, NUM_BINS - 1.0);
    }

    void addLine(double low, double high, double period) {
        int lowBin = getBin(low);
        int highBin = getBin(high);
        if (lowBin == highBin) {
            m_times[lowBin] += period;
            return;
        }
        double time = period / (high - low);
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

// The times between the edges, seconds.
class Edges {
public:
    TimeSum periods;
    TimeSum rises;
    TimeSum falls;
    TimeSum positives;
    TimeSum negatives;

    Edges(double low, double middle, double high) : m_low(low), m_middle(middle), m_high(high) {
    }

    void add(const SampleBlock &block) {
        if (block.isAfterGap) {
            endRun();
        }
        for (size_t i = 0; i < block.count; i++) {
            double value = block.values[i];
            if (isnan(value)) {
                endRun();
                continue;
            }
            // where the line from the sample before to this one crosses the level
            auto getCrossing = [&](double level) {
                return m_time + ((double)i - 1 + (level - m_previous) / (value - m_previous)) * block.period;
            };
            int newZone = value < m_low ? 0 : value < m_middle ? 1 : value > m_high ? 3 : 2;
            if (newZone != m_zone) {
                if (m_zone >= 0 && newZone > m_zone) {
                    if (m_zone == 0) {
                        m_lowUp = getCrossing(m_low);
                    }
                    if (m_zone <= 1 && newZone >= 2) {
                        m_middleUp = getCrossing(m_middle);
                    }
                    if (newZone == 3 && m_state == -1) {
                        rises.add(getCrossing(m_high) - m_lowUp);
                        if (!isnan(m_lastRising)) {
                            periods.add(m_middleUp - m_lastRising);
                        }
                        if (!isnan(m_lastFalling)) {
                            negatives.add(m_middleUp - m_lastFalling);
                        }
                        m_lastRising = m_middleUp;
                    }
                } else if (m_zone >= 0) {
                    if (m_zone == 3) {
                        m_highDown = getCrossing(m_high);
                    }
                    if (m_zone >= 2 && newZone <= 1) {
                        m_middleDown = getCrossing(m_middle);
                    }
                    if (newZone == 0 && m_state == 1) {
                        falls.add(getCrossing(m_low) - m_highDown);
                        if (!isnan(m_lastRising)) {
                            positives.add(m_middleDown - m_lastRising);
                        }
                        m_lastFalling = m_middleDown;
                    }
                }
                if (newZone == 3) {
                    m_state = 1;
                } else if (newZone == 0) {
                    m_state = -1;
                }
                m_zone = newZone;
            }
            m_previous = value;
        }
        m_time += (double)block.count * block.period;
    }

private:
    double m_low;
    double m_middle;
    double m_high;
    // of the first sample of the block
    double m_time = 0;
    double m_previous = NAN;
    // The zone of the sample before: 0 below low, 1 below middle, 2 up to high, 3 above
    // it; -1 not known. Only a sample in another zone crosses a level.
    int m_zone = -1;
    // -1 below low last, 1 above high last, 0 neither yet
    int m_state = 0;
    // the last crossings: low and middle upwards, high and middle downwards
    double m_lowUp = NAN;
    double m_middleUp = NAN;
    double m_highDown = NAN;
    double m_middleDown = NAN;
    // the middle of the last edges
    double m_lastRising = NAN;
    double m_lastFalling = NAN;

    void endRun() {
        m_zone = -1;
        m_state = 0;
        m_lastRising = NAN;
        m_lastFalling = NAN;
    }
};

bool measure(SampleReader &reader, const std::function<bool()> &isCancelled, Measurements &measurements) {
    Measurements m;
    measurements = m;
    // false: cancelled too
    auto read = [&](const std::function<void(const SampleBlock &block)> &onBlock) {
        bool isStopped = false;
        bool ok = reader.read([&](const SampleBlock &block) {
            onBlock(block);
            isStopped = isCancelled();
            return !isStopped;
        });
        return ok && !isStopped;
    };

    float lowest;
    float highest;
    if (!reader.getRange(lowest, highest)) {
        return false;
    }
    double min = lowest;
    double max = highest;
    m.min = min;
    m.max = max;

    // of the values minus shift: fewer digits are lost for a small ripple on a large value
    double shift = (min + max) / 2;
    double time = 0;
    double sum = 0;
    double sumOfSquares = 0;
    Histogram histogram(min, max);
    bool ok = read([&](const SampleBlock &block) {
        size_t count = 0;
        double blockSum = 0;
        double blockSumOfSquares = 0;
        for (size_t i = 0; i < block.count; i++) {
            if (!isnan(block.values[i])) {
                double value = block.values[i] - shift;
                count++;
                blockSum += value;
                blockSumOfSquares += value * value;
            }
        }
        m.count += count;
        time += (double)count * block.period;
        sum += blockSum * block.period;
        sumOfSquares += blockSumOfSquares * block.period;
        if (min < max) {
            histogram.add(block);
        }
    });
    if (!ok || m.count == 0) {
        return false;
    }
    double mean = sum / time;
    double meanOfSquares = sumOfSquares / time;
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

    histogram.finish();
    m.top = histogram.getLevel(NUM_BINS / 2, NUM_BINS, NUM_BINS - 1, max);
    m.base = histogram.getLevel(0, NUM_BINS / 2, 0, min);
    if (m.top - m.base < MIN_AMPLITUDE * (max - min)) {
        m.top = max;
        m.base = min;
    }
    m.amplitude = m.top - m.base;
    m.overshoot = (max - m.top) / m.amplitude * 100;
    m.undershoot = (m.base - min) / m.amplitude * 100;

    Edges edges(m.base + m.amplitude * EDGE_LOW, m.base + m.amplitude * EDGE_MIDDLE, m.base + m.amplitude * EDGE_HIGH);
    if (!read([&](const SampleBlock &block) { edges.add(block); })) {
        return false;
    }
    m.period = edges.periods.getMean();
    m.frequency = 1 / m.period;
    m.riseTime = edges.rises.getMean();
    m.fallTime = edges.falls.getMean();
    m.positiveWidth = edges.positives.getMean();
    m.negativeWidth = edges.negatives.getMean();
    m.positiveDuty = m.positiveWidth / m.period * 100;
    m.negativeDuty = m.negativeWidth / m.period * 100;
    measurements = m;
    return true;
}

// samples that are in memory
class ValuesReader : public SampleReader {
public:
    ValuesReader(const float *values, size_t count, double period) : m_block({ values, count, 0, period, true }) {
    }

    uint64_t getCount() override {
        return m_block.count;
    }

    double getPeriod() override {
        return m_block.period;
    }

    bool getRange(float &min, float &max) override {
        min = INFINITY;
        max = -INFINITY;
        for (size_t i = 0; i < m_block.count; i++) {
            // (false for a NAN)
            if (m_block.values[i] < min) {
                min = m_block.values[i];
            }
            if (m_block.values[i] > max) {
                max = m_block.values[i];
            }
        }
        return min <= max;
    }

    bool read(const OnBlock &onBlock) override {
        onBlock(m_block);
        return true;
    }

private:
    SampleBlock m_block;
};

bool measure(const float *values, size_t count, double period, Measurements &measurements) {
    ValuesReader reader(values, count, period);
    return measure(reader, [] { return false; }, measurements);
}

} // namespace analysis
} // namespace eez
