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

/* The recorded samples that are analysed: of the history, a recording or a DLOG file. */

#include <stdint.h>

#include <string>

#include <bb3/history/data_source.h>

namespace eez {
namespace analysis {

// the most samples of a range that are read
static const uint32_t MAX_RECORDED_SAMPLES = 1 << 20;

// See history::getSamples, in a job of the source. The text tells why there are none, empty: samples
// has some.
std::string readRecordedSamples(history_view::DataSource &source, const std::string &sourceKey, const std::string &fieldName,
                                double from, double to, history::Samples &samples);

} // namespace analysis
} // namespace eez
