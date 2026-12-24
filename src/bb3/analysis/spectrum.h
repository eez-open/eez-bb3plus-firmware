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

/* The spectrum of the samples of a signal, its harmonics and THD.

The spectrum is the FFT of the samples minus their mean, times a window, zero padded to a
power of 2. The fundamental is the strongest peak (or the strongest near the frequency
given), its frequency made exact from the phases of the two halves of the samples. The
harmonics are measured at the whole multiples of it (HarmonicsMethod).

The same as in the Scope of EEZ Studio, packages/instrument/window/waveform/ui/spectrum.ts.
A change here has to be made there too; tests/unit/analysis_vectors.h has the results of
Studio. */

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#include <memory>
#include <string>
#include <vector>

namespace eez {
namespace analysis {

enum Window {
    // the narrowest peaks, but a frequency that doesn't fit whole periods into the samples
    // leaks far into the other bins
    WINDOW_RECTANGULAR,
    // narrow peaks; a peak between two bins shows up to 1.4 dB lower
    WINDOW_HANN,
    // leakage below -92 dB: small harmonics next to a large fundamental; a peak between two
    // bins shows up to 0.8 dB lower
    WINDOW_BLACKMAN_HARRIS,
    // the height of a peak is exact (within 0.01 dB) wherever its frequency is, the widest
    // peaks
    WINDOW_FLAT_TOP,
    NUM_WINDOWS
};
const char *getWindowName(Window window);

enum HarmonicsMethod {
    // from the power of the bins around each harmonic
    HARMONICS_FFT,
    // the Fourier integral over the newest whole periods of the fundamental, no window (as a
    // power analyzer)
    HARMONICS_SYNCHRONOUS,
    // IEC 61000-4-7: windows of about 200 ms (10 periods at 50 Hz, 12 at 60 Hz) one after
    // another, without a window function, the RMS of their harmonics, subgroups or groups
    HARMONICS_IEC
};

// IEC 61000-4-7: the harmonic alone, with the bins next to it, or with the bins half way to
// the next harmonics
enum IecValue {
    IEC_HARMONIC,
    IEC_SUBGROUP,
    IEC_GROUP
};

struct SpectrumOptions {
    Window window = WINDOW_BLACKMAN_HARRIS;
    HarmonicsMethod method = HARMONICS_SYNCHRONOUS;
    // measured, the fundamental is the first
    int harmonics = 40;
    // it is looked for near this frequency (Hz), 0: the strongest peak
    double fundamental = 0;
    IecValue iecValue = IEC_GROUP;
    // the smoothing of IEC 61000-4-7, with the time constant 1.5 s
    bool iecSmoothing = false;
};

// NAN if it is not there
struct Harmonic {
    // 1 is the fundamental
    int number = 0;
    // Hz
    double frequency = NAN;
    // in the unit of the values, NAN at or above half the sample rate
    double rms = NAN;
    // of the fundamental
    double percent = NAN;
    // degrees from -180 to 180, of the cosine, relative to the fundamental (phase - number *
    // phase of the fundamental, so it doesn't depend on the time); NAN if too small to have one
    double phase = NAN;
    // with the smoothing (rms is the smoothed value of the newest window): the highest and
    // the mean of the smoothed values of the windows
    double smoothedMax = NAN;
    double smoothedMean = NAN;
};

struct SpectrumPower {
    bool isKnown = false;
    // the mean of voltage * current
    double active = NAN;
    double voltageRms = NAN;
    double currentRms = NAN;
    // active / (voltageRms * currentRms)
    double powerFactor = NAN;
};

struct SpectrumResult {
    double sampleRate = NAN;
    // the values given, and the ones analysed: the newest without a missing one, at most
    // MAX_SPECTRUM_SAMPLES
    size_t numSamples = 0;
    size_t numUsedSamples = 0;
    size_t fftSize = 0;
    // Hz of a bin of the FFT, and of a bin of the samples used (the resolution, without the
    // zero padding)
    double binWidth = NAN;
    double resolution = NAN;
    // the RMS of a sine at the frequency of each bin (bin 0: the absolute mean),
    // fftSize / 2 + 1 bins
    std::vector<float> rms;
    // of the samples used (synchronous and IEC: of the whole periods)
    double dc = NAN;
    double acRms = NAN;
    double totalRms = NAN;
    // Hz, NAN if none was found
    double fundamental = NAN;
    std::vector<Harmonic> harmonics;
    // % of the fundamental: the harmonics measured; all but the DC and the fundamental
    double thd = NAN;
    double thdN = NAN;
    HarmonicsMethod method = HARMONICS_FFT;
    IecValue iecValue = IEC_GROUP;
    // the periods of the fundamental in the samples (synchronous: the ones measured, IEC: in
    // a window)
    double periods = NAN;
    // IEC: the windows measured
    int windows = 0;
    bool isSmoothed = false;
    // with a voltage: over the newest whole periods of the fundamental, or all the samples
    // analysed without one
    SpectrumPower power;
    // why the harmonics are not there or not exact
    std::string warning;
};

static const size_t MAX_SPECTRUM_SAMPLES = 1 << 18;
static const size_t MIN_SPECTRUM_SAMPLES = 16;

// It keeps the tables of the last sizes, so one that is used again is faster. One thread at
// a time.
class SpectrumAnalyzer {
public:
    SpectrumAnalyzer();
    ~SpectrumAnalyzer();

    // Of the values, period seconds apart, NAN for a missing one. False if there are too few.
    // voltage: the values of a voltage at the same times (NAN where there is none), for the
    // power of the values that are a current.
    bool analyze(const float *values, size_t count, double period, const SpectrumOptions &options, SpectrumResult &result,
                 const float *voltage = nullptr);

private:
    struct Implementation;
    std::unique_ptr<Implementation> m_implementation;
};

// THD relative to the total of the fundamental and the harmonics (THD-R) from THD relative to
// the fundamental (THD-F), both in %. Also for THD+N.
double getThdOfTotal(double thdOfFundamental);

} // namespace analysis
} // namespace eez
