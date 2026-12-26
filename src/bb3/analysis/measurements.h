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

/* The measurements of the samples of a signal: the mean, RMS, frequency, rise time...

The same as in the Scope of EEZ Studio: SampleBuffer.getStats in
packages/instrument/window/waveform/ui/sample-buffer.ts. A change here has to be made there
too; tests/unit/analysis_vectors.h has the results of Studio. */

#include <math.h>
#include <stddef.h>

#include <functional>

#include <bb3/analysis/sample_reader.h>

namespace eez {
namespace analysis {

// The edges, parts of the amplitude above the base: from below the low level to above the
// high level is a rising edge (the noise between them is not an edge), the rise and the
// fall times are between them, the widths and the period between the crossings of the
// middle level.
static constexpr double EDGE_LOW = 0.1;
static constexpr double EDGE_MIDDLE = 0.5;
static constexpr double EDGE_HIGH = 0.9;

// NAN if it is not there (e.g. the period without two rising edges). Times in seconds,
// the overshoot, the undershoot and the duty cycles in %.
struct Measurements {
    // the samples with a value
    size_t count = 0;
    double mean = NAN;
    double rms = NAN;
    // the RMS of the values minus the mean (the standard deviation): the ripple and the
    // noise
    double acRms = NAN;
    double min = NAN;
    double max = NAN;
    // the most common value of the upper and of the lower half of the range (a flat top or
    // base, also with noise), or the max and the min (a sine, a triangle, pulses up and down
    // from the middle)
    double top = NAN;
    double base = NAN;
    double amplitude = NAN;
    // above the top, below the base (% of the amplitude)
    double overshoot = NAN;
    double undershoot = NAN;
    double period = NAN;
    double frequency = NAN;
    double riseTime = NAN;
    double fallTime = NAN;
    // from a rising to the next falling edge, from a falling to the next rising edge
    double positiveWidth = NAN;
    double negativeWidth = NAN;
    double positiveDuty = NAN;
    double negativeDuty = NAN;
};

// Of the values, period seconds apart, NAN for a missing one: no edge and no period goes
// over it. The times are the averages of all the edges, each where the line between two
// samples crosses the level. False if there are no values.
bool measure(const float *values, size_t count, double period, Measurements &measurements);

// The same of all the samples of the reader. A sample counts as much as its period is long, and no edge and no period
// goes over a gap. It reads the samples twice, until isCancelled returns true. False also if it was cancelled or the
// samples can't be read.
bool measure(SampleReader &reader, const std::function<bool()> &isCancelled, Measurements &measurements);

} // namespace analysis
} // namespace eez
