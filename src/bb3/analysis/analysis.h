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

/* The thread of the analysis: a long one doesn't hold up the threads the samples come from. */

#include <functional>
#include <string>

#include <bb3/analysis/spectrum.h>

namespace eez {
namespace analysis {

// Runs the job in the thread of the analysis, any thread. A job with the same key that has not
// started yet is dropped, so each user of the analysis has its own. The analyzer is the same for
// all the jobs, for its tables.
void post(const std::string &key, std::function<void(SpectrumAnalyzer &analyzer)> job);

} // namespace analysis
} // namespace eez
