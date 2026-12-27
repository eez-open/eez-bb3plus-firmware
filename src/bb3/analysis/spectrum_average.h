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

/* The averages of the analyses of a spectrum one after another, so the noise floor and the
small values settle. They are of the power of each bin and of each harmonic: the noise floor
gets smooth, not lower.

The same as in the Scope of EEZ Studio,
packages/instrument/window/waveform/ui/spectrum-average.ts. A change here has to be made there
too. */

#include <memory>

#include <bb3/analysis/spectrum.h>

namespace eez {
namespace analysis {

enum AverageMode {
    // as power analyzers: each new analysis weighs 1 / count (the first ones equally until
    // count are there), the older ones fade out
    AVERAGE_EXPONENTIAL,
    // the last count analyses equally
    AVERAGE_LINEAR,
    // the highest value of each bin so far; the harmonics of the newest analysis
    AVERAGE_PEAK_HOLD
};

class SpectrumAverager {
public:
    SpectrumAverager();
    ~SpectrumAverager();

    void reset();
    // Adds the newest result, average is the average with it. It starts again when the mode,
    // the count or the bins change. A result without a fundamental leaves the harmonics as
    // they are.
    void add(const SpectrumResult &result, AverageMode mode, int count, SpectrumResult &average);
    // False: the average would start again with this result.
    bool isContinuedBy(const SpectrumResult &result, AverageMode mode, int count) const;
    // of the analyses added since the start
    int getCount() const;

private:
    struct Implementation;
    std::unique_ptr<Implementation> m_implementation;
};

} // namespace analysis
} // namespace eez
