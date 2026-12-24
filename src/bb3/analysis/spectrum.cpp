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

#include <bb3/analysis/spectrum.h>

#include <algorithm>

namespace eez {
namespace analysis {

static const double PI = 3.14159265358979323846;
static const double SQRT_2 = 1.41421356237309504880;

// IEC 61000-4-7: the windows are the whole periods nearest to this (s); the time constant of
// the smoothing (s)
static const double IEC_WINDOW_TIME = 0.2;
static const double IEC_SMOOTHING_TIME = 1.5;

// The fundamental is a peak at least this many times the average power of the other bins
// (13 dB), else it is noise. The frequency given is looked for within this part of it.
static const double FUNDAMENTAL_MIN_RATIO = 20;
static const double FUNDAMENTAL_SEARCH = 0.1;
// the phase of a harmonic this much below the fundamental (-80 dB) is noise
static const double PHASE_MIN_RATIO = 1e-4;
// at least this part of the whole periods that fit (see measureSynchronous)
static const double SYNC_MIN_PERIODS = 0.75;
// a start this near a sample (samples) is as good as at it
static const double SYNC_OFFSET_SAME = 0.01;

struct WindowInfo {
    const char *name;
    // w[n] = a0 - a1 cos(2 pi n / M) + a2 cos(4 pi n / M) - ... (periodic)
    std::vector<double> coefficients;
    // The half width of the main lobe (bins of the samples used): the power of a harmonic is
    // summed over it. The harmonics need at least twice this many periods not to overlap.
    int halfWidth;
};

static const WindowInfo &getWindowInfo(Window window) {
    static const WindowInfo WINDOWS[] = {
        { "Rectangular", { 1 }, 1 },
        { "Hann", { 0.5, 0.5 }, 2 },
        { "Blackman-Harris", { 0.35875, 0.48829, 0.14128, 0.01168 }, 4 },
        { "Flat top", { 0.21557895, 0.41663158, 0.277263158, 0.083578947, 0.006947368 }, 5 }
    };
    return WINDOWS[window < NUM_WINDOWS ? window : WINDOW_RECTANGULAR];
}

const char *getWindowName(Window window) {
    return getWindowInfo(window).name;
}

struct Complex {
    double re = 0;
    double im = 0;
};

////////////////////////////////////////////////////////////////////////////////
// FFT

class Fft {
public:
    // The DFT of the real values from bin 0 to size / 2, the size is a power of 2: by an FFT
    // of size / 2 complex values, the even and the odd ones.
    void transform(const std::vector<double> &values, std::vector<Complex> &bins) {
        size_t half = values.size() / 2;
        makeTables(values.size());
        m_values.resize(half);
        for (size_t i = 0; i < half; i++) {
            m_values[m_reverse[i]] = { values[2 * i], values[2 * i + 1] };
        }
        transformValues();

        bins.resize(half + 1);
        for (size_t k = 0; k <= half; k++) {
            const Complex &a = m_values[k % half];
            const Complex &b = m_values[(half - k) % half];
            // the transforms of the even and of the odd values
            Complex even = { (a.re + b.re) / 2, (a.im - b.im) / 2 };
            Complex odd = { (a.im + b.im) / 2, -(a.re - b.re) / 2 };
            // (e^(-j pi) is not in the table)
            Complex w = k < half ? m_rotations[k] : Complex{ -1, 0 };
            bins[k] = { even.re + odd.re * w.re - odd.im * w.im, even.im + odd.re * w.im + odd.im * w.re };
        }
    }

private:
    // e^(-j 2 pi k / size), k < size / 2
    std::vector<Complex> m_rotations;
    std::vector<uint32_t> m_reverse;
    std::vector<Complex> m_values;

    void makeTables(size_t size) {
        size_t half = size / 2;
        if (m_rotations.size() == half) {
            return;
        }
        m_rotations.resize(half);
        for (size_t k = 0; k < half; k++) {
            double angle = 2 * PI * k / size;
            m_rotations[k] = { cos(angle), -sin(angle) };
        }
        m_reverse.assign(half, 0);
        for (size_t i = 1; i < half; i++) {
            m_reverse[i] = m_reverse[i / 2] / 2 + (i % 2 == 1 ? (uint32_t)(half / 2) : 0);
        }
    }

    // radix 2, the values are in the reversed order of the bits
    void transformValues() {
        size_t size = m_values.size();
        Complex *values = m_values.data();
        for (size_t length = 2; length <= size; length *= 2) {
            size_t half = length / 2;
            // the rotations are of twice the size
            size_t step = 2 * (size / length);
            for (size_t start = 0; start < size; start += length) {
                Complex *a = values + start;
                Complex *b = a + half;
                const Complex *w = m_rotations.data();
                for (size_t k = 0; k < half; k++, w += step) {
                    double re = b[k].re * w->re - b[k].im * w->im;
                    double im = b[k].re * w->im + b[k].im * w->re;
                    b[k] = { a[k].re - re, a[k].im - im };
                    a[k] = { a[k].re + re, a[k].im + im };
                }
            }
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
// Windows

struct WindowValues {
    Window window;
    std::vector<double> values;
    double sum = 0;
    double sumOfSquares = 0;
};

// The last ones: of the spectrum and of the refinement of the fundamental, and the number of
// the samples can change by one from one analysis to the next.
class WindowCache {
public:
    std::shared_ptr<const WindowValues> get(Window window, size_t length) {
        auto found = std::find_if(m_items.begin(), m_items.end(), [&](const std::shared_ptr<const WindowValues> &item) {
            return item->window == window && item->values.size() == length;
        });
        if (found != m_items.end()) {
            return *found;
        }
        const std::vector<double> &coefficients = getWindowInfo(window).coefficients;
        std::vector<double> cosines(length);
        for (size_t i = 0; i < length; i++) {
            cosines[i] = cos(2 * PI * i / length);
        }
        auto item = std::make_shared<WindowValues>();
        item->window = window;
        item->values.resize(length);
        for (size_t n = 0; n < length; n++) {
            double value = coefficients[0];
            for (size_t i = 1; i < coefficients.size(); i++) {
                double term = coefficients[i] * cosines[i * n % length];
                value += i % 2 == 1 ? -term : term;
            }
            item->values[n] = value;
            item->sum += value;
            item->sumOfSquares += value * value;
        }
        m_items.insert(m_items.begin(), item);
        if (m_items.size() > SIZE) {
            m_items.pop_back();
        }
        return item;
    }

private:
    static const size_t SIZE = 4;
    std::vector<std::shared_ptr<const WindowValues>> m_items;
};

////////////////////////////////////////////////////////////////////////////////
// Single frequencies

// the angle 2 pi * cycles, cycles reduced to [0, 1) first (exact for many cycles)
static double turn(double cycles) {
    return 2 * PI * (cycles - floor(cycles));
}

static double wrapPhase(double radians) {
    double phase = fmod(radians, 2 * PI);
    if (phase <= -PI) {
        phase += 2 * PI;
    } else if (phase > PI) {
        phase -= 2 * PI;
    }
    return phase;
}

// The sum of (values[n] - mean) * weights[n] * e^(-j 2 pi frequency n), the frequency in
// cycles per sample.
static Complex getWindowedDft(const double *values, double mean, const std::vector<double> &weights, double frequency) {
    double stepRe = cos(2 * PI * frequency);
    double stepIm = -sin(2 * PI * frequency);
    Complex sum;
    double re = 1;
    double im = 0;
    for (size_t n = 0; n < weights.size(); n++) {
        if (n % 1024 == 0) {
            // without the rounding errors of the rotations
            double angle = turn(frequency * n);
            re = cos(angle);
            im = -sin(angle);
        }
        double value = (values[n] - mean) * weights[n];
        sum.re += value * re;
        sum.im += value * im;
        double t = re * stepRe - im * stepIm;
        im = re * stepIm + im * stepRe;
        re = t;
    }
    return sum;
}

// So many frequencies at once are about as fast as one, each value depends on the two before.
static const size_t GOERTZEL_SIZE = 8;

// For each frequency (cycles per sample) the sum of values[n] * e^(-j 2 pi frequency n), n
// from 0 to count - 1 (Goertzel).
static void getGoertzelSums(const double *values, size_t count, const double *frequencies, Complex *sums) {
    double coefficients[GOERTZEL_SIZE];
    for (size_t k = 0; k < GOERTZEL_SIZE; k++) {
        coefficients[k] = 2 * cos(2 * PI * frequencies[k]);
    }
    double s1[GOERTZEL_SIZE] = {};
    double s2[GOERTZEL_SIZE] = {};
    for (size_t i = 0; i < count; i++) {
        double value = values[i];
        for (size_t k = 0; k < GOERTZEL_SIZE; k++) {
            double s = value + coefficients[k] * s1[k] - s2[k];
            s2[k] = s1[k];
            s1[k] = s;
        }
    }
    for (size_t k = 0; k < GOERTZEL_SIZE; k++) {
        // y = s1 - e^(-j omega) s2 is the sum times e^(j omega (count - 1))
        double omega = 2 * PI * frequencies[k];
        double re = s1[k] - cos(omega) * s2[k];
        double im = sin(omega) * s2[k];
        double angle = -turn(frequencies[k] * (double)(count - 1));
        sums[k] = { re * cos(angle) - im * sin(angle), re * sin(angle) + im * cos(angle) };
    }
}

// the value at the time (samples), linear between the samples
static double getValueAt(const std::vector<double> &values, double time) {
    size_t i = std::min((size_t)time, values.size() - 2);
    return values[i] + (values[i + 1] - values[i]) * (time - (double)i);
}

// For each frequency (cycles per sample) the integral of the values, linear between the
// samples, times e^(-j 2 pi frequency t), between two times (samples, also between two
// samples): the trapezoidal rule, the sum of the samples between them by Goertzel.
static void integrate(const std::vector<double> &values, double from, double to, const std::vector<double> &frequencies,
                      std::vector<Complex> &integrals) {
    double first = ceil(from);
    double last = floor(to);
    double fromValue = getValueAt(values, from);
    double toValue = getValueAt(values, to);
    double firstValue = getValueAt(values, first);
    double lastValue = getValueAt(values, last);
    integrals.resize(frequencies.size());
    for (size_t i = 0; i < frequencies.size(); i += GOERTZEL_SIZE) {
        size_t count = std::min(GOERTZEL_SIZE, frequencies.size() - i);
        double group[GOERTZEL_SIZE] = {};
        std::copy_n(frequencies.begin() + i, count, group);
        Complex sums[GOERTZEL_SIZE];
        if (first <= last) {
            getGoertzelSums(values.data() + (size_t)first, (size_t)(last - first) + 1, group, sums);
        }
        for (size_t k = 0; k < count; k++) {
            auto at = [&](double time, double value) {
                double angle = -turn(group[k] * time);
                return Complex{ value * cos(angle), value * sin(angle) };
            };
            Complex a = at(from, fromValue);
            Complex b = at(to, toValue);
            Complex &integral = integrals[i + k];
            if (first > last) {
                // both between the same two samples
                integral = { (to - from) * (a.re + b.re) / 2, (to - from) * (a.im + b.im) / 2 };
                continue;
            }
            // the sum at the times from the first value
            double shift = -turn(group[k] * first);
            double re = sums[k].re * cos(shift) - sums[k].im * sin(shift);
            double im = sums[k].re * sin(shift) + sums[k].im * cos(shift);
            Complex f = at(first, firstValue);
            Complex l = at(last, lastValue);
            integral.re = re - (f.re + l.re) / 2 + (first - from) * (a.re + f.re) / 2 + (to - last) * (l.re + b.re) / 2;
            integral.im = im - (f.im + l.im) / 2 + (first - from) * (a.im + f.im) / 2 + (to - last) * (l.im + b.im) / 2;
        }
    }
}

// the integral of the values, or of their squares, as integrate
static double integrateValues(const std::vector<double> &values, double from, double to, bool square) {
    auto at = [&](double time) {
        double value = getValueAt(values, time);
        return square ? value * value : value;
    };
    double first = ceil(from);
    double last = floor(to);
    if (first > last) {
        return (to - from) * (at(from) + at(to)) / 2;
    }
    double sum = 0;
    for (size_t i = (size_t)first; i <= (size_t)last; i++) {
        sum += square ? values[i] * values[i] : values[i];
    }
    return sum - (at(first) + at(last)) / 2 + (first - from) * (at(from) + at(first)) / 2 + (to - last) * (at(last) + at(to)) / 2;
}

static void measureDcRms(SpectrumResult &result, const std::vector<double> &values, double from, double to) {
    double dc = integrateValues(values, from, to, false) / (to - from);
    double meanOfSquares = integrateValues(values, from, to, true) / (to - from);
    result.dc = dc;
    result.acRms = sqrt(std::max(0.0, meanOfSquares - dc * dc));
    result.totalRms = sqrt(std::max(0.0, meanOfSquares));
}

struct Sine {
    double rms;
    // radians, of the cosine, at the first value
    double phase;
};

// The coefficient of e^(j 2 pi f t) is the integral / length, the cosine has twice its size.
static Sine getSine(const Complex &integral, double length) {
    return { SQRT_2 * hypot(integral.re, integral.im) / length, atan2(integral.im, integral.re) };
}

////////////////////////////////////////////////////////////////////////////////
// The harmonics

// The frequency (cycles per sample) as Hz of the result.
static Harmonic &addHarmonic(SpectrumResult &result, int number, double frequency) {
    Harmonic harmonic;
    harmonic.number = number;
    harmonic.frequency = frequency * result.sampleRate;
    result.harmonics.push_back(harmonic);
    return result.harmonics.back();
}

// The RMS from the power of the bins of the main lobe around each harmonic
// (2 sum |X|^2 / (fftSize sum w^2), Parseval), the phase from the strongest bin, moved to the
// exact frequency: the window is symmetric around its center (samples).
static void measureFromBins(SpectrumResult &result, const std::vector<Complex> &bins, const std::vector<double> &power,
                            const WindowValues &window, double center, double frequency, int numHarmonics, double lobe) {
    double fftSize = (double)result.fftSize;
    double half = fftSize / 2;
    for (int number = 1; number <= numHarmonics; number++) {
        double harmonicFrequency = number * frequency;
        Harmonic &harmonic = addHarmonic(result, number, harmonicFrequency);
        if (harmonicFrequency >= 0.5) {
            continue;
        }
        double bin = harmonicFrequency * fftSize;
        size_t from = (size_t)std::max(1.0, ceil(bin - lobe));
        size_t to = (size_t)std::min(half, floor(bin + lobe));
        size_t strongest = std::min(std::max((size_t)round(bin), from), to);
        double sum = 0;
        for (size_t k = from; k <= to; k++) {
            sum += power[k];
            if (power[k] > power[strongest]) {
                strongest = k;
            }
        }
        harmonic.rms = sqrt(2 * sum / (fftSize * window.sumOfSquares));
        harmonic.phase = atan2(bins[strongest].im, bins[strongest].re) + turn((strongest / fftSize - harmonicFrequency) * center);
    }
}

// Over the newest whole periods of the fundamental: the Fourier integral of the values, no
// window. The phases at the first value.
//
// Linear between two samples is wrong across an edge (a square wave): of the whole periods
// that fit, from SYNC_MIN_PERIODS of the most, the number whose samples are closest to a whole
// number (e.g. 45 periods of 204.8 samples are 9216 samples), so the start is (nearly) at a
// sample.
static void measureSynchronous(SpectrumResult &result, const std::vector<double> &values, double frequency, int numHarmonics) {
    double last = (double)(values.size() - 1);
    double mostPeriods = floor(last * frequency);
    if (mostPeriods < 1) {
        result.warning = "Less than one period of the fundamental: no synchronous harmonics";
        return;
    }
    double periods = mostPeriods;
    double bestOffset = INFINITY;
    for (double p = mostPeriods; p >= std::max(1.0, ceil(mostPeriods * SYNC_MIN_PERIODS)); p--) {
        double samples = p / frequency;
        double offset = fabs(samples - round(samples));
        // the most periods of those within SYNC_OFFSET_SAME of the best
        if (offset < bestOffset - SYNC_OFFSET_SAME) {
            bestOffset = offset;
            periods = p;
        }
    }
    result.periods = periods;
    double from = last - periods / frequency;
    measureDcRms(result, values, from, last);

    std::vector<double> frequencies;
    for (int number = 1; number <= numHarmonics && number * frequency < 0.5; number++) {
        frequencies.push_back(number * frequency);
    }
    std::vector<Complex> integrals;
    integrate(values, from, last, frequencies, integrals);
    for (int number = 1; number <= numHarmonics; number++) {
        Harmonic &harmonic = addHarmonic(result, number, number * frequency);
        if ((size_t)number <= integrals.size()) {
            Sine sine = getSine(integrals[number - 1], last - from);
            harmonic.rms = sine.rms;
            harmonic.phase = sine.phase;
        }
    }
}

struct IecBin {
    // from the bin of the harmonic
    int offset;
    // in the sum of the squares
    double weight;
};

// The bins are 1 / window apart (5 Hz at 50 Hz). A group goes half way to the next harmonics,
// the bins there count half.
static std::vector<IecBin> getIecBins(IecValue value, int periods) {
    if (value == IEC_HARMONIC) {
        return { { 0, 1 } };
    }
    if (value == IEC_SUBGROUP) {
        return { { -1, 1 }, { 0, 1 }, { 1, 1 } };
    }
    std::vector<IecBin> bins;
    for (int offset = -(periods / 2); offset <= periods / 2; offset++) {
        bins.push_back({ offset, 2 * abs(offset) == periods ? 0.5 : 1 });
    }
    return bins;
}

// As IEC 61000-4-7: windows of IEC_WINDOW_TIME one after another to the newest sample, the
// harmonic, its subgroup or its group of each window, and their RMS over the windows. The
// phases from the bins of the harmonics, relative to the fundamental in each window, averaged
// as vectors.
//
// smoothing: the values of the windows through the first-order low pass of IEC 61000-4-7,
// y += (x - y) / alpha, alpha = 1 / (1 - e^(-window / 1.5 s)) (8.01 for 200 ms), from the
// value of the first window.
static void measureIec(SpectrumResult &result, const std::vector<double> &values, double frequency, int numHarmonics,
                       IecValue value, bool smoothing) {
    int periods = std::max(1, (int)round(IEC_WINDOW_TIME * frequency * result.sampleRate));
    double length = periods / frequency;
    double last = (double)(values.size() - 1);
    int windows = (int)floor(last / length);
    if (windows < 1) {
        result.warning = "Less than one IEC window (" + std::to_string(periods) + " periods of the fundamental): a longer time is needed";
        return;
    }
    result.periods = periods;
    result.windows = windows;
    result.isSmoothed = smoothing;
    double from = last - windows * length;
    measureDcRms(result, values, from, last);

    struct Bin {
        int number;
        IecBin bin;
    };
    std::vector<Bin> bins;
    std::vector<double> frequencies;
    std::vector<IecBin> iecBins = getIecBins(value, periods);
    for (int number = 1; number <= numHarmonics && number * frequency < 0.5; number++) {
        for (const IecBin &bin : iecBins) {
            double binFrequency = (number * periods + bin.offset) * frequency / periods;
            if (binFrequency < 0.5) {
                bins.push_back({ number, bin });
                frequencies.push_back(binFrequency);
            }
        }
    }

    struct Sums {
        // of the squares of the values of the windows
        double power = 0;
        double smoothed = 0;
        double smoothedMax = 0;
        double smoothedSum = 0;
        Complex phase;
        // the square of the value in the window
        double windowPower = 0;
    };
    std::vector<Sums> sums(numHarmonics);
    double alpha = 1 / (1 - exp(-length / result.sampleRate / IEC_SMOOTHING_TIME));
    std::vector<Complex> integrals;
    for (int window = 0; window < windows; window++) {
        double start = from + window * length;
        // (not after the last value by a rounding error)
        double end = std::min(start + length, last);
        integrate(values, start, end, frequencies, integrals);
        for (auto &sum : sums) {
            sum.windowPower = 0;
        }
        double phase1 = 0;
        for (size_t i = 0; i < bins.size(); i++) {
            Sums &sum = sums[bins[i].number - 1];
            Sine sine = getSine(integrals[i], end - start);
            sum.windowPower += bins[i].bin.weight * sine.rms * sine.rms;
            if (bins[i].bin.offset == 0) {
                if (bins[i].number == 1) {
                    phase1 = sine.phase;
                }
                double phase = sine.phase - bins[i].number * phase1;
                sum.phase.re += sine.rms * cos(phase);
                sum.phase.im += sine.rms * sin(phase);
            }
        }
        for (auto &sum : sums) {
            sum.power += sum.windowPower;
            double windowValue = sqrt(sum.windowPower);
            sum.smoothed = window == 0 ? windowValue : sum.smoothed + (windowValue - sum.smoothed) / alpha;
            sum.smoothedMax = std::max(sum.smoothedMax, sum.smoothed);
            sum.smoothedSum += sum.smoothed;
        }
    }

    for (int number = 1; number <= numHarmonics; number++) {
        Harmonic &harmonic = addHarmonic(result, number, number * frequency);
        if (number * frequency < 0.5) {
            const Sums &sum = sums[number - 1];
            if (smoothing) {
                harmonic.rms = sum.smoothed;
                harmonic.smoothedMax = sum.smoothedMax;
                harmonic.smoothedMean = sum.smoothedSum / windows;
            } else {
                harmonic.rms = sqrt(sum.power / windows);
            }
            // already relative to the fundamental (its phase is 0)
            harmonic.phase = number == 1 ? 0 : atan2(sum.phase.im, sum.phase.re);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// The analysis

// Of the samples from <= i < to, the ones without a voltage left out.
static SpectrumPower measurePower(const std::vector<double> &current, const float *voltage, size_t from, size_t to) {
    size_t count = 0;
    double sumVi = 0;
    double sumV2 = 0;
    double sumI2 = 0;
    for (size_t i = from; i < to; i++) {
        double v = voltage[i];
        if (!isnan(v)) {
            sumVi += v * current[i];
            sumV2 += v * v;
            sumI2 += current[i] * current[i];
            count++;
        }
    }
    SpectrumPower power;
    if (count > 0) {
        power.isKnown = true;
        power.active = sumVi / count;
        power.voltageRms = sqrt(sumV2 / count);
        power.currentRms = sqrt(sumI2 / count);
        power.powerFactor = power.active / (power.voltageRms * power.currentRms);
    }
    return power;
}

struct SpectrumAnalyzer::Implementation {
    Fft fft;
    WindowCache windows;
    std::vector<double> values;
    std::vector<double> input;
    std::vector<Complex> bins;
    std::vector<double> power;

    // The frequency of the fundamental (cycles per sample) from its estimate: the change of
    // its phase from the first to the second half of the values (the same window on both, so
    // its effect cancels). Without enough periods in a half for the window, or if it moves more
    // than a bin, the estimate.
    double refineFrequency(double mean, double estimate) {
        size_t half = values.size() / 2;
        double periods = half * estimate;
        if (periods < 3) {
            return estimate;
        }
        auto window = windows.get(periods >= 8 ? WINDOW_BLACKMAN_HARRIS : WINDOW_HANN, half);
        double frequency = estimate;
        for (int iteration = 0; iteration < 2; iteration++) {
            Complex a = getWindowedDft(values.data(), mean, window->values, frequency);
            Complex b = getWindowedDft(values.data() + half, mean, window->values, frequency);
            // the phase of b relative to a, minus what the frequency explains
            double change = atan2(b.im * a.re - b.re * a.im, b.re * a.re + b.im * a.im);
            frequency += wrapPhase(change - turn(frequency * half)) / (2 * PI * half);
        }
        return fabs(frequency - estimate) <= 1.0 / values.size() ? frequency : estimate;
    }
};

SpectrumAnalyzer::SpectrumAnalyzer() : m_implementation(std::make_unique<Implementation>()) {
}

SpectrumAnalyzer::~SpectrumAnalyzer() {
}

bool SpectrumAnalyzer::analyze(const float *allValues, size_t numSamples, double period, const SpectrumOptions &options,
                               SpectrumResult &result, const float *voltage) {
    result = SpectrumResult();
    // the newest ones without a missing one
    size_t start = numSamples;
    while (start > 0 && numSamples - start < MAX_SPECTRUM_SAMPLES && !isnan(allValues[start - 1])) {
        start--;
    }
    size_t count = numSamples - start;
    if (count < MIN_SPECTRUM_SAMPLES || !(period > 0)) {
        return false;
    }
    if (voltage) {
        voltage += start;
    }

    std::vector<double> &values = m_implementation->values;
    values.assign(allValues + start, allValues + numSamples);
    double sum = 0;
    for (double value : values) {
        sum += value;
    }
    double mean = sum / count;
    double sumOfSquares = 0;
    for (double value : values) {
        sumOfSquares += (value - mean) * (value - mean);
    }

    // the spectrum
    size_t fftSize = MIN_SPECTRUM_SAMPLES;
    while (fftSize < count) {
        fftSize *= 2;
    }
    size_t half = fftSize / 2;
    const WindowInfo &windowInfo = getWindowInfo(options.window);
    auto window = m_implementation->windows.get(options.window, count);
    std::vector<double> &input = m_implementation->input;
    input.assign(fftSize, 0);
    for (size_t i = 0; i < count; i++) {
        input[i] = (values[i] - mean) * window->values[i];
    }
    std::vector<Complex> &bins = m_implementation->bins;
    m_implementation->fft.transform(input, bins);
    std::vector<double> &power = m_implementation->power;
    power.resize(half + 1);
    result.rms.resize(half + 1);
    for (size_t k = 0; k <= half; k++) {
        power[k] = bins[k].re * bins[k].re + bins[k].im * bins[k].im;
        result.rms[k] = (float)(SQRT_2 * sqrt(power[k]) / window->sum);
    }
    result.rms[0] = (float)fabs(mean);

    double sampleRate = 1 / period;
    result.sampleRate = sampleRate;
    result.numSamples = numSamples;
    result.numUsedSamples = count;
    result.fftSize = fftSize;
    result.binWidth = sampleRate / fftSize;
    result.resolution = sampleRate / count;
    result.dc = mean;
    result.acRms = sqrt(sumOfSquares / count);
    result.totalRms = sqrt(mean * mean + result.acRms * result.acRms);
    result.method = options.method;
    result.iecValue = options.iecValue;
    if (voltage) {
        // over whole periods when the fundamental is found
        result.power = measurePower(values, voltage, 0, count);
    }

    // the bins of the FFT per bin of the samples (the zero padding)
    double padding = (double)fftSize / count;
    double lobe = windowInfo.halfWidth * padding;

    // the fundamental: the strongest peak above the bins of the DC
    double searchFrom = std::max(1.0, ceil((windowInfo.halfWidth + 1) * padding));
    double searchTo = (double)half - 1;
    if (options.fundamental > 0) {
        double bin = options.fundamental / sampleRate * fftSize;
        searchFrom = std::max(searchFrom, floor(bin * (1 - FUNDAMENTAL_SEARCH)));
        searchTo = std::min(searchTo, ceil(bin * (1 + FUNDAMENTAL_SEARCH)));
    }
    if (searchFrom > searchTo) {
        result.warning = !(options.fundamental > 0) ? "Too few samples" :
            options.fundamental < sampleRate / 2 ? "The fundamental given is too low for the samples analysed" :
            "The fundamental given is above half the sample rate";
        return true;
    }
    size_t from = (size_t)searchFrom;
    size_t to = (size_t)searchTo;
    size_t peak = from;
    for (size_t k = from + 1; k <= to; k++) {
        if (power[k] > power[peak]) {
            peak = k;
        }
    }
    size_t lobeFrom = (size_t)std::max(1.0, ceil(peak - lobe));
    size_t lobeTo = (size_t)std::min((double)half, floor(peak + lobe));
    double lobePower = 0;
    double lobeMoment = 0;
    for (size_t k = lobeFrom; k <= lobeTo; k++) {
        lobePower += power[k];
        lobeMoment += k * power[k];
    }
    // the average power of the bins searched outside the lobe
    double otherPower = 0;
    size_t otherBins = 0;
    for (size_t k = from; k <= to; k++) {
        if (k < lobeFrom || k > lobeTo) {
            otherPower += power[k];
            otherBins++;
        }
    }
    if (!(power[peak] > 0) || (otherBins > 0 && power[peak] < FUNDAMENTAL_MIN_RATIO * otherPower / otherBins)) {
        result.warning = options.fundamental > 0 ? "No peak near the fundamental given" : "No fundamental: no peak above the noise";
        return true;
    }

    // cycles per sample: the centroid of the lobe, then from the phases
    double frequency = m_implementation->refineFrequency(mean, lobeMoment / lobePower / fftSize);
    result.fundamental = frequency * sampleRate;
    result.periods = count * frequency;
    double wholePeriods = floor((count - 1) * frequency);
    if (voltage && wholePeriods >= 1) {
        // to the nearest sample
        result.power = measurePower(values, voltage, count - (size_t)round(wholePeriods / frequency), count);
    }

    int numHarmonics = std::max(1, options.harmonics);
    if (options.method == HARMONICS_SYNCHRONOUS) {
        measureSynchronous(result, values, frequency, numHarmonics);
    } else if (options.method == HARMONICS_IEC) {
        measureIec(result, values, frequency, numHarmonics, options.iecValue, options.iecSmoothing);
    } else {
        double center = options.window == WINDOW_RECTANGULAR ? (count - 1) / 2.0 : count / 2.0;
        measureFromBins(result, bins, power, *window, center, frequency, numHarmonics, lobe);
        int needed = 2 * windowInfo.halfWidth;
        if (result.periods < needed) {
            result.warning = std::string(windowInfo.name) + " needs at least " + std::to_string(needed) +
                " periods of the fundamental to separate the harmonics";
        }
    }

    // THD of the harmonics measured. THD+N of all but the DC and the fundamental: synchronous
    // and IEC over the whole periods, FFT from the bins outside their lobes (the RMS of the
    // samples is exact only over whole periods).
    double h1 = result.harmonics.empty() ? NAN : result.harmonics[0].rms;
    if (!(h1 > 0)) {
        return true;
    }
    double harmonicsPower = 0;
    for (size_t i = 1; i < result.harmonics.size(); i++) {
        double rms = result.harmonics[i].rms;
        if (!isnan(rms)) {
            harmonicsPower += rms * rms;
        }
    }
    double distortionAndNoise;
    if (options.method == HARMONICS_FFT) {
        double bin = frequency * fftSize;
        double binsPower = 0;
        for (size_t k = (size_t)floor(lobe) + 1; k <= half; k++) {
            if (k < bin - lobe || k > bin + lobe) {
                binsPower += power[k];
            }
        }
        distortionAndNoise = sqrt(2 * binsPower / (fftSize * window->sumOfSquares));
    } else {
        distortionAndNoise = sqrt(std::max(0.0, result.acRms * result.acRms - h1 * h1));
    }
    result.thd = sqrt(harmonicsPower) / h1 * 100;
    result.thdN = distortionAndNoise / h1 * 100;
    double phase1 = result.harmonics[0].phase;
    for (Harmonic &harmonic : result.harmonics) {
        harmonic.percent = harmonic.rms / h1 * 100;
        harmonic.phase = harmonic.rms >= h1 * PHASE_MIN_RATIO ?
            wrapPhase(harmonic.phase - harmonic.number * phase1) * 180 / PI : NAN;
    }
    return true;
}

double getThdOfTotal(double thdOfFundamental) {
    double ratio = thdOfFundamental / 100;
    return ratio / sqrt(1 + ratio * ratio) * 100;
}

} // namespace analysis
} // namespace eez
