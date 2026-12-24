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

/* A module reads on its own clock, which is up to some hundred ppm off the one of BB3+. After
10 s two modules are then more than a millisecond apart, if the samples are placed by the
period of the stream. The sync pulses give the real time of some samples, and this makes the
real period from them. */

#include <vector>

namespace eez {
namespace history {

// the clock of a module is not off by more than this part
static constexpr double MAX_CLOCK_ERROR = 1e-3;

// The time (seconds) a sample starts at.
struct SampleTime {
    // the number of the sample
    double position;
    double time;
};

// Of the samples from first to end (not in it), without a gap: the time of the first one, and in
// period, which is the best one known before, the one that fits their times best. The
// period stays as it is if the times are of less than a second, or if they don't fit a clock,
// e.g. the first ones after the start of a stream are from before the first sync pulse. times
// are in the order of their positions, with one at first or before it.
double fitSampleTimes(const std::vector<SampleTime> &times, double first, double end, double &period);

} // namespace history
} // namespace eez
