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

// The analysis of samples (src/bb3/analysis): its results for test signals are the ones of
// the Studio Scope (analysis_vectors.h), and against values that are known.

#include <math.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <vector>

#include <bb3/analysis/analysis.h>
#include <bb3/analysis/longest_run.h>
#include <bb3/analysis/measurements.h>
#include <bb3/analysis/spectrum.h>
#include <bb3/analysis/spectrum_average.h>
#include <bb3/analysis/spectrum_limits.h>

#include "test.h"

using namespace eez::analysis;

namespace {

struct Signal {
    double rate;
    int count;
    double dc;
    double noise; // RMS
    int gap; // the sample without a value, -1: none
    double dead; // the sum of the sines is what is over it, 0 below it
    double square[3]; // amplitude, frequency, phase (periods)
    struct Sine {
        double amplitude;
        double frequency;
        double phase; // radians
        int first; // sample
    };
    std::vector<Sine> sines;
};

struct MeasurementsCase {
    int signal;
    size_t count;
    double values[18];
};

struct HarmonicCase {
    double rms, phase, smoothedMax, smoothedMean;
};

struct ResultCase {
    // 0: no result
    size_t numUsedSamples;
    size_t fftSize;
    size_t highestBin;
    double bins[3]; // the bin 0, the highest one, the RMS of all but the bin 0
    double values[8]; // DC, AC RMS, total RMS, fundamental, periods, windows, THD, THD+N
    double power[4];
    const char *warning;
    std::vector<HarmonicCase> harmonics;
};

struct SpectrumCase {
    int signal;
    int voltage;
    SpectrumOptions options;
    ResultCase result;
};

struct AverageCase {
    AverageMode mode;
    int count;
    std::vector<int> signals;
    int averagedCount;
    ResultCase result;
};

struct LimitCase {
    SpectrumOptions spectrumOptions;
    LimitOptions options;
    LimitVerdict verdict;
    int worst; // number of the harmonic
    size_t numNotes;
    double values[3]; // threshold, POHC, its limit
    struct Item {
        LimitStatus status;
        double values[5]; // limit, mean, max, percent, maxPercent
    };
    std::vector<Item> harmonics;
};

#include "analysis_vectors.h"

const double PI = 3.14159265358979323846;

// as makeValues of make-analysis-vectors.mjs
std::vector<float> makeValues(const Signal &signal) {
    std::vector<float> values(signal.count);
    double seed = 1;
    for (int i = 0; i < signal.count; i++) {
        double value = 0;
        for (const auto &sine : signal.sines) {
            if (i >= sine.first) {
                value += sine.amplitude * sin(2 * PI * sine.frequency * i / signal.rate + sine.phase);
            }
        }
        value = signal.dc + copysign(std::max(fabs(value) - signal.dead, 0.0), value);
        if (signal.square[0] > 0) {
            value += fmod(i * signal.square[1] / signal.rate + signal.square[2], 1) < 0.5 ? signal.square[0] : -signal.square[0];
        }
        if (signal.noise > 0) {
            seed = fmod(seed * 16807, 2147483647);
            value += (seed / 2147483647 - 0.5) * signal.noise * sqrt(12);
        }
        values[i] = i == signal.gap ? NAN : (float)value;
    }
    return values;
}

// The case that is checked, for the text of a failure.
std::string g_case;

void checkNear(const char *what, double actual, double expected, double tolerance) {
    if (isnan(expected) ? !isnan(actual) : !(fabs(actual - expected) <= tolerance)) {
        FAIL("%s: %s is %.12g instead of %.12g", g_case.c_str(), what, actual, expected);
    }
}

bool analyze(SpectrumAnalyzer &analyzer, int signal, const SpectrumOptions &options, SpectrumResult &result, int voltage = -1) {
    std::vector<float> values = makeValues(SIGNALS[signal]);
    std::vector<float> voltageValues;
    if (voltage >= 0) {
        voltageValues = makeValues(SIGNALS[voltage]);
        voltageValues.resize(values.size(), NAN);
    }
    return analyzer.analyze(values.data(), values.size(), 1 / SIGNALS[signal].rate, options, result,
                            voltage >= 0 ? voltageValues.data() : nullptr);
}

// Gives the samples of the parts in blocks. There is a gap between two parts.
class PartsReader : public SampleReader {
public:
    struct Part {
        std::vector<float> values;
        double period;
    };
    std::vector<Part> parts;
    size_t blockSize;
    bool isReadable = true;
    int numBlocks = 0;

    PartsReader(const std::vector<Part> &parts_, size_t blockSize_) : parts(parts_), blockSize(blockSize_) {
    }

    uint64_t getCount() override {
        uint64_t count = 0;
        for (const Part &part : parts) {
            count += part.values.size();
        }
        return count;
    }

    double getPeriod() override {
        return parts.back().period;
    }

    bool getRange(float &min, float &max) override {
        min = max = NAN;
        for (const Part &part : parts) {
            for (float value : part.values) {
                min = fminf(min, value);
                max = fmaxf(max, value);
            }
        }
        return min <= max;
    }

    bool read(const OnBlock &onBlock) override {
        for (const Part &part : parts) {
            for (size_t i = 0; i < part.values.size(); i += blockSize) {
                numBlocks++;
                if (!onBlock({ part.values.data() + i, std::min(blockSize, part.values.size() - i), 0, part.period, i == 0 })) {
                    return true;
                }
            }
        }
        return isReadable;
    }
};

bool measureParts(PartsReader reader, Measurements &m) {
    return measure(reader, [] { return false; }, m);
}

void checkResult(const SpectrumResult &result, const ResultCase &expected) {
    CHECK_EQ(result.numUsedSamples, expected.numUsedSamples);
    CHECK_EQ(result.fftSize, expected.fftSize);
    CHECK_EQ(result.rms.size(), expected.fftSize / 2 + 1);
    // a sample can be another float by a rounding of the sine, so the results are not equal
    double tolerance = 1e-7 * expected.values[2];

    size_t highest = 1;
    double sum = 0;
    for (size_t k = 1; k < result.rms.size(); k++) {
        highest = result.rms[k] > result.rms[highest] ? k : highest;
        sum += (double)result.rms[k] * result.rms[k];
    }
    CHECK_EQ(highest, expected.highestBin);
    checkNear("bin 0", result.rms[0], expected.bins[0], 1e-6 * expected.values[2]);
    checkNear("the highest bin", result.rms[highest], expected.bins[1], 1e-6 * expected.values[2]);
    checkNear("the bins", sqrt(sum), expected.bins[2], 1e-6 * expected.bins[2]);

    checkNear("DC", result.dc, expected.values[0], tolerance);
    checkNear("AC RMS", result.acRms, expected.values[1], tolerance);
    checkNear("RMS", result.totalRms, expected.values[2], tolerance);
    checkNear("fundamental", result.fundamental, expected.values[3], 1e-7 * expected.values[3]);
    checkNear("periods", result.periods, expected.values[4], 1e-7 * expected.values[4]);
    checkNear("windows", result.windows, expected.values[5], 0);
    checkNear("THD", result.thd, expected.values[6], 2e-5);
    checkNear("THD+N", result.thdN, expected.values[7], 2e-5);

    const double power[] = { result.power.active, result.power.voltageRms, result.power.currentRms, result.power.powerFactor };
    for (int i = 0; i < 4; i++) {
        checkNear("power", power[i], expected.power[i], 1e-6 * fabs(expected.power[i]));
    }

    if (result.warning != expected.warning) {
        FAIL("%s: the warning is %s", g_case.c_str(), result.warning.c_str());
    }
    CHECK_EQ(result.harmonics.size(), expected.harmonics.size());
    for (size_t i = 0; i < std::min(result.harmonics.size(), expected.harmonics.size()); i++) {
        const Harmonic &harmonic = result.harmonics[i];
        const HarmonicCase &e = expected.harmonics[i];
        CHECK_EQ(harmonic.number, i + 1);
        checkNear("harmonic frequency", harmonic.frequency, (i + 1) * expected.values[3], 1e-6 * expected.values[3]);
        checkNear("harmonic RMS", harmonic.rms, e.rms, tolerance);
        checkNear("harmonic percent", harmonic.percent, e.rms / expected.harmonics[0].rms * 100, 2e-5);
        checkNear("harmonic max", harmonic.smoothedMax, e.smoothedMax, tolerance);
        checkNear("harmonic mean", harmonic.smoothedMean, e.smoothedMean, tolerance);
        // (a small one has a phase near the limit of -80 dB or not)
        double ratio = e.rms / expected.harmonics[0].rms;
        if (fabs(ratio - 1e-4) > 1e-6) {
            checkNear("harmonic phase", isnan(e.phase) ? harmonic.phase : remainder(harmonic.phase - e.phase, 360),
                      isnan(e.phase) ? NAN : 0, 1e-5 / ratio);
        }
    }
}

} // namespace

TEST(analysis_measurements_as_studio) {
    for (const auto &c : MEASUREMENTS) {
        g_case = "signal " + std::to_string(c.signal);
        std::vector<float> values = makeValues(SIGNALS[c.signal]);
        Measurements m;
        CHECK(measure(values.data(), values.size(), 1 / SIGNALS[c.signal].rate, m));
        CHECK_EQ(m.count, c.count);
        const double results[] = {
            m.mean, m.rms, m.acRms, m.min, m.max, m.top, m.base, m.amplitude, m.overshoot, m.undershoot, m.period, m.frequency,
            m.riseTime, m.fallTime, m.positiveWidth, m.negativeWidth, m.positiveDuty, m.negativeDuty
        };
        const char *names[] = {
            "mean", "rms", "acRms", "min", "max", "top", "base", "amplitude", "overshoot", "undershoot", "period", "frequency",
            "riseTime", "fallTime", "positiveWidth", "negativeWidth", "positiveDuty", "negativeDuty"
        };
        for (int i = 0; i < 18; i++) {
            // the ones in the unit of the signal relative to its size
            double size = i < 8 ? std::max(fabs(c.values[3]), fabs(c.values[4])) : i < 10 ? 100 : fabs(c.values[i]);
            checkNear(names[i], results[i], c.values[i], 1e-6 * size);
        }
    }
}

TEST(analysis_measurements_of_blocks) {
    for (const auto &c : MEASUREMENTS) {
        std::vector<float> values = makeValues(SIGNALS[c.signal]);
        double period = 1 / SIGNALS[c.signal].rate;
        Measurements whole;
        CHECK(measure(values.data(), values.size(), period, whole));
        for (size_t blockSize : { 1, 7, 1000 }) {
            g_case = "signal " + std::to_string(c.signal) + " in blocks of " + std::to_string(blockSize);
            Measurements m;
            CHECK(measureParts({ { { values, period } }, blockSize }, m));
            CHECK_EQ(m.count, whole.count);
            const double results[][2] = {
                { m.mean, whole.mean }, { m.rms, whole.rms }, { m.acRms, whole.acRms }, { m.min, whole.min }, { m.max, whole.max },
                { m.top, whole.top }, { m.base, whole.base }, { m.period, whole.period }, { m.riseTime, whole.riseTime },
                { m.fallTime, whole.fallTime }, { m.positiveWidth, whole.positiveWidth }, { m.negativeWidth, whole.negativeWidth }
            };
            double size = std::max(fabs(whole.min), fabs(whole.max));
            for (int i = 0; i < 12; i++) {
                checkNear("a measurement", results[i][0], results[i][1], 1e-9 * (i < 7 ? size : fabs(results[i][1])));
            }
        }
    }
}

TEST(analysis_measurements_of_all_parts) {
    // 1 and 3, 50 samples each, from the first sample of 3 on
    auto makeSquare = [](int count, float low, float high) {
        std::vector<float> values;
        for (int i = 0; i < count; i++) {
            values.push_back(i / 50 % 2 ? low : high);
        }
        return values;
    };
    Measurements m;

    // The second part is as long, but has only a tenth of the samples. All the values are of the time.
    g_case = "two periods";
    std::vector<float> slow(100, 5.0f);
    CHECK(measureParts({ { { makeSquare(1000, 1, 3), 1e-4 }, { slow, 1e-3 } }, 64 }, m));
    CHECK_EQ(m.count, 1100);
    checkNear("mean", m.mean, (1 + 3 + 5 + 5) / 4.0, 1e-9);
    checkNear("RMS", m.rms, sqrt((1 + 9 + 25 + 25) / 4.0), 1e-9);
    checkNear("AC RMS", m.acRms, sqrt((1 + 9 + 25 + 25) / 4.0 - 3.5 * 3.5), 1e-9);
    checkNear("top", m.top, 5, 1e-6);
    checkNear("base", m.base, 1, 1e-2);

    // The edges are the ones of all the parts, but not over a gap: the time of it is not known.
    g_case = "a gap";
    std::vector<float> square = makeSquare(1000, 1, 3);
    CHECK(measureParts({ { { square, 1e-4 }, { square, 1e-4 }, { { 1, 1, 3, 3, 1, 1 }, 1e-4 } }, 64 }, m));
    CHECK_EQ(m.count, 2006);
    checkNear("period", m.period, 100e-4, 1e-9);
    // the ones of the long parts, 9 in each (the first one starts before it), and the short one
    checkNear("positive width", m.positiveWidth, (2 * 9 * 50 + 2) / 19.0 * 1e-4, 1e-9);
    // a missing sample is a gap too
    square[525] = NAN;
    CHECK(measureParts({ { { square, 1e-4 } }, 64 }, m));
    CHECK_EQ(m.count, 999);
    checkNear("period", m.period, 100e-4, 1e-9);
    checkNear("positive width", m.positiveWidth, 50e-4, 1e-9);

    // no values, one part without them, the same value in all
    std::vector<float> none(100, NAN);
    CHECK(!measureParts({ { { none, 1e-4 } }, 64 }, m) && m.count == 0 && isnan(m.rms));
    CHECK(measureParts({ { { none, 1e-4 }, { slow, 1e-3 } }, 64 }, m) && m.count == 100 && m.rms == 5 && m.acRms == 0 && isnan(m.period));
}

TEST(analysis_measurements_cancelled) {
    std::vector<float> values;
    for (int i = 0; i < 1000; i++) {
        values.push_back((float)(i % 20));
    }
    Measurements m;
    // in both passes
    for (int numBlocks : { 1, 9, 10, 11, 19 }) {
        PartsReader reader({ { values, 1e-4 } }, 100);
        CHECK(!measure(reader, [&] { return reader.numBlocks == numBlocks; }, m));
        CHECK_EQ(reader.numBlocks, numBlocks);
        CHECK(m.count == 0 && isnan(m.rms));
    }
    PartsReader reader({ { values, 1e-4 } }, 100);
    CHECK(measure(reader, [&] { return reader.numBlocks == 21; }, m) && m.count == 1000);
    reader.isReadable = false;
    CHECK(!measure(reader, [] { return false; }, m) && m.count == 0);
}

TEST(analysis_measurements_known) {
    // 100 Hz, 25 % high, rises over 5 samples
    std::vector<float> values;
    for (int i = 0; i < 1000; i++) {
        int k = i % 100;
        values.push_back(k < 4 ? 1 + 2 * k * 0.25f : k < 25 ? 3 : 1);
    }
    Measurements m;
    CHECK(measure(values.data(), values.size(), 1e-4, m));
    g_case = "pulse";
    checkNear("top", m.top, 3, 1e-6);
    checkNear("base", m.base, 1, 1e-6);
    checkNear("frequency", m.frequency, 100, 1e-6);
    checkNear("rise time", m.riseTime, 0.8 * 4e-4, 1e-8);
    checkNear("fall time", m.fallTime, 0.8 * 1e-4, 1e-8);
    checkNear("positive width", m.positiveWidth, (24.5 - 2) * 1e-4, 1e-8);
    checkNear("negative duty", m.negativeDuty, 77.5, 1e-4);

    // no values, one value, no edges
    CHECK(!measure(values.data(), 0, 1, m) && m.count == 0 && isnan(m.mean));
    float none = NAN;
    CHECK(!measure(&none, 1, 1, m));
    CHECK(measure(values.data(), 1, 1, m) && m.rms == 1 && m.amplitude == 0 && isnan(m.frequency) && isnan(m.riseTime));
}

TEST(analysis_spectrum_as_studio) {
    SpectrumAnalyzer analyzer;
    for (size_t i = 0; i < SPECTRUMS.size(); i++) {
        const SpectrumCase &c = SPECTRUMS[i];
        g_case = "spectrum " + std::to_string(i) + ", signal " + std::to_string(c.signal);
        SpectrumResult result;
        CHECK(analyze(analyzer, c.signal, c.options, result, c.voltage));
        CHECK_EQ(result.numSamples, SIGNALS[c.signal].count);
        checkResult(result, c.result);
    }
}

TEST(analysis_spectrum_too_few_samples) {
    SpectrumAnalyzer analyzer;
    SpectrumResult result;
    std::vector<float> values(100, 1.0f);
    CHECK(!analyzer.analyze(values.data(), 15, 0.001, SpectrumOptions(), result));
    CHECK(!analyzer.analyze(values.data(), 0, 0.001, SpectrumOptions(), result));
    CHECK(!analyzer.analyze(values.data(), 100, 0, SpectrumOptions(), result));
    // a constant has a spectrum but no fundamental
    CHECK(analyzer.analyze(values.data(), 100, 0.001, SpectrumOptions(), result));
    CHECK(isnan(result.fundamental) && result.harmonics.empty() && !result.warning.empty() && result.rms[0] == 1);
    values[90] = NAN;
    CHECK(!analyzer.analyze(values.data(), 100, 0.001, SpectrumOptions(), result));
}

TEST(analysis_average_as_studio) {
    SpectrumAnalyzer analyzer;
    for (size_t i = 0; i < AVERAGES.size(); i++) {
        const AverageCase &c = AVERAGES[i];
        g_case = "average " + std::to_string(i);
        SpectrumAverager averager;
        SpectrumResult average;
        for (int signal : c.signals) {
            SpectrumResult result;
            CHECK(analyze(analyzer, signal, SpectrumOptions(), result));
            averager.add(result, c.mode, c.count, average);
        }
        CHECK_EQ(averager.getCount(), c.averagedCount);
        checkResult(average, c.result);
    }
}

TEST(analysis_average_with_a_measured_rate) {
    std::vector<float> values(1000);
    for (size_t i = 0; i < values.size(); i++) {
        values[i] = (float)sin(2 * 3.14159265358979323846 * 0.05 * (double)i);
    }
    SpectrumAnalyzer analyzer;
    SpectrumAverager averager;
    SpectrumResult average;
    for (int i = 0; i < 4; i++) {
        SpectrumResult result;
        CHECK(analyzer.analyze(values.data(), values.size(), 0.001 * (1 + i * 20e-6), SpectrumOptions(), result));
        averager.add(result, AVERAGE_LINEAR, 8, average);
    }
    CHECK_EQ(averager.getCount(), 4);
    // another rate starts again
    SpectrumResult result;
    CHECK(analyzer.analyze(values.data(), values.size(), 0.0011, SpectrumOptions(), result));
    averager.add(result, AVERAGE_LINEAR, 8, average);
    CHECK_EQ(averager.getCount(), 1);
}

TEST(analysis_limits_as_studio) {
    SpectrumAnalyzer analyzer;
    // the signal "current"
    int signal = -1;
    for (const auto &c : SPECTRUMS) {
        signal = c.voltage >= 0 && signal < 0 ? c.signal : signal;
    }
    for (size_t i = 0; i < LIMITS.size(); i++) {
        const LimitCase &c = LIMITS[i];
        g_case = "limits " + std::to_string(i);
        SpectrumResult result;
        CHECK(analyze(analyzer, signal, c.spectrumOptions, result));
        LimitCheck check = checkLimits(result, c.options);
        CHECK_EQ(check.verdict, c.verdict);
        CHECK_EQ(check.reason.empty(), c.verdict != LIMIT_VERDICT_NONE);
        CHECK_EQ(check.worst >= 0 ? check.harmonics[check.worst].number : 0, c.worst);
        CHECK_EQ(check.notes.size(), c.numNotes);
        checkNear("threshold", check.threshold, c.values[0], 1e-6);
        checkNear("POHC", check.pohc, c.values[1], 1e-6);
        checkNear("POHC limit", check.pohcLimit, c.values[2], 1e-9);
        CHECK_EQ(check.harmonics.size(), c.harmonics.size());
        for (size_t k = 0; k < std::min(check.harmonics.size(), c.harmonics.size()); k++) {
            const HarmonicLimit &item = check.harmonics[k];
            CHECK_EQ(item.number, k + 2);
            CHECK_EQ(item.status, c.harmonics[k].status);
            const double values[] = { item.limit, item.mean, item.max, item.percent, item.maxPercent };
            for (int n = 0; n < 5; n++) {
                checkNear("limit", values[n], c.harmonics[k].values[n], n < 3 ? 1e-6 : 1e-3);
            }
        }
    }
}

TEST(analysis_longest_run) {
    LongestRun run;
    CHECK(run.getCount() == 0);
    const float samples[] = { 1, 2, NAN, 3, 4, 5 };
    run.add(samples, 6);
    CHECK(run.getFirst() == 3 && run.getCount() == 3 && run.getPosition() == 6 && run.getNumValues() == 5);
    // it goes on
    run.add(10);
    CHECK(run.getFirst() == 3 && run.getCount() == 13);
    // the first one of the same length
    run.addMissing(4);
    run.add(13);
    CHECK(run.getFirst() == 3);
    run.end();
    run.add(14);
    CHECK(run.getFirst() == 33 && run.getCount() == 14 && run.getPosition() == 47 && run.getNumValues() == 42);
}

TEST(analysis_thread) {
    std::vector<float> values = makeValues(SIGNALS[0]);
    std::mutex mutex;
    std::condition_variable condition;
    bool isDone = false;
    SpectrumResult result;
    post("test", [&](SpectrumAnalyzer &analyzer) {
        std::lock_guard<std::mutex> lock(mutex);
        analyzer.analyze(values.data(), values.size(), 1 / SIGNALS[0].rate, SpectrumOptions(), result);
        isDone = true;
        condition.notify_all();
    });
    std::unique_lock<std::mutex> lock(mutex);
    CHECK(condition.wait_for(lock, std::chrono::seconds(10), [&] { return isDone; }));
    CHECK(fabs(result.fundamental - 50) < 1e-6);
}

TEST(analysis_thd_of_total) {
    g_case = "THD-R";
    checkNear("10 %", getThdOfTotal(10), 100 / sqrt(101), 1e-9);
    checkNear("100 %", getThdOfTotal(100), 100 / sqrt(2), 1e-9);
}
