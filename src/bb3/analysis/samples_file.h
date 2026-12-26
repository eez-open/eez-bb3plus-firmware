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

/* The samples of a signal, or its spectrum, as a DLOG file with one column (dlog_file.h). */

#include <string>

#include <bb3/analysis/spectrum.h>
#include <bb3/dlog/dlog_file.h>
#include <bb3/history/samples.h>

namespace eez {
namespace analysis {

// yAxis: the unit, the names and the colors of the column. startTime: UTC of the first sample,
// seconds since 1970. An existing file is replaced. False if it can't be written, then there is no
// file.
bool writeSamplesFile(const std::string &filePath, const history::Samples &samples, double startTime, const dlog_file::YAxis &yAxis);
// The horizontal axis is the frequency: a row for each bin of the spectrum. yScaleType: how the values are shown.
bool writeSpectrumFile(const std::string &filePath, const SpectrumResult &spectrum, double startTime, const dlog_file::YAxis &yAxis,
                       dlog_file::ScaleType yScaleType);

} // namespace analysis
} // namespace eez
