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

#include <bb3/analysis/spectrum_average.h>

#include <algorithm>

namespace eez {
namespace analysis {

static const double PI = 3.14159265358979323846;
// the phase of an averaged harmonic this much below the fundamental (-80 dB) is noise
static const double PHASE_MIN_RATIO = 1e-4;
// the sample rate is measured, so it changes a bit each time
static const double MAX_BIN_WIDTH_CHANGE = 1e-3;

// The averages of arrays of values added one after another, exponential or linear. Linear
// keeps the last arrays and their sum, which is made again from them once per count: without
// the rounding errors and a NAN that is not in them any more. T: of the kept values.
template <typename T>
class ArrayAverage {
public:
    std::vector<double> values;

    ArrayAverage(size_t size, AverageMode mode, int count) : values(size), m_isLinear(mode == AVERAGE_LINEAR), m_count(count) {
        if (m_isLinear) {
            m_sum.resize(size);
        }
    }

    // input(i) is the value i
    template <typename Input>
    void add(Input input) {
        m_added++;
        int filled = std::min(m_added, m_count);
        size_t size = values.size();
        if (!m_isLinear) {
            for (size_t i = 0; i < size; i++) {
                values[i] += (input(i) - values[i]) / filled;
            }
            return;
        }

        if (m_kept.size() < (size_t)m_count) {
            m_kept.emplace_back(size, (T)0);
        }
        std::vector<T> &kept = m_kept[(m_added - 1) % m_count];
        for (size_t i = 0; i < size; i++) {
            m_sum[i] -= kept[i];
            kept[i] = (T)input(i);
            m_sum[i] += kept[i];
        }
        if (m_added % m_count == 0) {
            std::fill(m_sum.begin(), m_sum.end(), 0);
            for (const auto &array : m_kept) {
                for (size_t i = 0; i < size; i++) {
                    m_sum[i] += array[i];
                }
            }
        }
        for (size_t i = 0; i < size; i++) {
            values[i] = m_sum[i] / filled;
        }
    }

private:
    bool m_isLinear;
    int m_count;
    int m_added = 0;
    std::vector<double> m_sum;
    std::vector<std::vector<T>> m_kept;
};

struct SpectrumAverager::Implementation {
    // what is averaged
    AverageMode mode = AVERAGE_EXPONENTIAL;
    int maxCount = 0;
    size_t fftSize = 0;
    double binWidth = 0;

    int count = 0;
    // the power of the bins (up to 64 x 131073 of them are kept)
    std::unique_ptr<ArrayAverage<float>> bins;
    // peak hold
    std::vector<float> peaks;
    // DC, AC power
    std::unique_ptr<ArrayAverage<double>> values;

    // of the harmonics: the power, and the vector of the phase relative to the fundamental
    struct Harmonics {
        ArrayAverage<double> power;
        ArrayAverage<double> re;
        ArrayAverage<double> im;
        // the fundamental, and the power of all but the DC and the fundamental
        ArrayAverage<double> values;

        Harmonics(size_t size, AverageMode mode, int count)
            : power(size, mode, count), re(size, mode, count), im(size, mode, count), values(2, mode, count) {
        }
    };
    std::unique_ptr<Harmonics> harmonics;

    bool isSame(const SpectrumResult &result, AverageMode newMode, int newCount) const {
        return count > 0 && newMode == mode && newCount == maxCount && result.fftSize == fftSize &&
            fabs(result.binWidth - binWidth) <= MAX_BIN_WIDTH_CHANGE * binWidth;
    }

    void addHarmonics(const SpectrumResult &result) {
        const std::vector<Harmonic> &added = result.harmonics;
        if (added.empty() || !(added[0].rms > 0)) {
            return;
        }
        if (!harmonics || harmonics->power.values.size() != added.size()) {
            harmonics = std::make_unique<Harmonics>(added.size(), mode, maxCount);
        }
        // the phase as a vector of the RMS, 0 without a phase
        auto getPhase = [&](size_t i) { return added[i].phase * PI / 180; };
        harmonics->power.add([&](size_t i) { return added[i].rms * added[i].rms; });
        harmonics->re.add([&](size_t i) { return isnan(added[i].phase) ? 0 : added[i].rms * cos(getPhase(i)); });
        harmonics->im.add([&](size_t i) { return isnan(added[i].phase) ? 0 : added[i].rms * sin(getPhase(i)); });
        double distortion = result.thdN / 100 * added[0].rms;
        harmonics->values.add([&](size_t i) { return i == 0 ? result.fundamental : isnan(distortion) ? 0 : distortion * distortion; });
    }

    void getHarmonics(const SpectrumResult &newest, SpectrumResult &average) const {
        if (!harmonics) {
            return;
        }
        const std::vector<double> &power = harmonics->power.values;
        double fundamental = harmonics->values.values[0];
        double h1 = sqrt(power[0]);
        double harmonicsPower = 0;
        average.harmonics.clear();
        for (size_t i = 0; i < power.size(); i++) {
            Harmonic harmonic;
            harmonic.number = (int)i + 1;
            harmonic.frequency = harmonic.number * fundamental;
            harmonic.rms = sqrt(power[i]);
            harmonic.percent = harmonic.rms / h1 * 100;
            double re = harmonics->re.values[i];
            double im = harmonics->im.values[i];
            if (hypot(re, im) >= h1 * PHASE_MIN_RATIO) {
                harmonic.phase = atan2(im, re) * 180 / PI;
            }
            if (i < newest.harmonics.size()) {
                // over all the samples already
                harmonic.smoothedMax = newest.harmonics[i].smoothedMax;
                harmonic.smoothedMean = newest.harmonics[i].smoothedMean;
            }
            if (i > 0 && !isnan(harmonic.rms)) {
                harmonicsPower += power[i];
            }
            average.harmonics.push_back(harmonic);
        }
        average.fundamental = fundamental;
        average.thd = sqrt(harmonicsPower) / h1 * 100;
        average.thdN = sqrt(harmonics->values.values[1]) / h1 * 100;
    }
};

SpectrumAverager::SpectrumAverager() : m_implementation(std::make_unique<Implementation>()) {
}

SpectrumAverager::~SpectrumAverager() {
}

void SpectrumAverager::reset() {
    m_implementation = std::make_unique<Implementation>();
}

int SpectrumAverager::getCount() const {
    return m_implementation->count;
}

bool SpectrumAverager::isContinuedBy(const SpectrumResult &result, AverageMode mode, int count) const {
    return m_implementation->isSame(result, mode, std::max(count, 1));
}

void SpectrumAverager::add(const SpectrumResult &result, AverageMode mode, int count, SpectrumResult &average) {
    count = std::max(count, 1);
    if (!isContinuedBy(result, mode, count)) {
        reset();
        m_implementation->mode = mode;
        m_implementation->maxCount = count;
        m_implementation->fftSize = result.fftSize;
        m_implementation->binWidth = result.binWidth;
    }
    Implementation &impl = *m_implementation;
    impl.count++;
    average = result;

    if (mode == AVERAGE_PEAK_HOLD) {
        impl.peaks.resize(result.rms.size());
        for (size_t k = 0; k < result.rms.size(); k++) {
            impl.peaks[k] = std::max(impl.peaks[k], result.rms[k]);
        }
        average.rms = impl.peaks;
        return;
    }

    if (!impl.bins) {
        impl.bins = std::make_unique<ArrayAverage<float>>(result.rms.size(), mode, count);
        impl.values = std::make_unique<ArrayAverage<double>>(2, mode, count);
    }
    impl.bins->add([&](size_t k) { return (double)result.rms[k] * result.rms[k]; });
    for (size_t k = 0; k < result.rms.size(); k++) {
        // (the sum of the linear average can be a little below 0 by a rounding error)
        average.rms[k] = (float)sqrt(std::max(0.0, impl.bins->values[k]));
    }
    impl.values->add([&](size_t i) { return i == 0 ? result.dc : result.acRms * result.acRms; });
    average.dc = impl.values->values[0];
    average.acRms = sqrt(std::max(0.0, impl.values->values[1]));
    average.totalRms = hypot(average.dc, average.acRms);
    impl.addHarmonics(result);
    impl.getHarmonics(result, average);
}

} // namespace analysis
} // namespace eez
