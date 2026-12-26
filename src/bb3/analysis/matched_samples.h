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

/* The voltage and the current of a power come from two streams or two traces, so their samples
can start at different times and have different periods. */

#include <stddef.h>

#include <vector>

#include <bb3/analysis/sample_reader.h>
#include <bb3/history/samples.h>

namespace eez {
namespace analysis {

// The times of two modules agree better than this, seconds. So much more of the voltage is read
// before and after the current, and with live samples the current ends so much earlier.
static const double MATCH_MARGIN = 1e-3;

// For each sample of times the value that samples have in its middle, NAN where they have none.
std::vector<float> matchSamples(const history::Samples &samples, const history::Samples &times);
// The same of all the samples of the reader, there can be gaps between them. False if they can't be read: all the
// values are NAN then.
bool matchSamples(SampleReader &samples, const history::Samples &times, std::vector<float> &values);

} // namespace analysis
} // namespace eez
