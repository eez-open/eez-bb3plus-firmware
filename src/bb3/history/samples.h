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

/* The samples of a field without a gap, for the measurements and the spectrum. */

#include <stdint.h>

#include <functional>
#include <string>
#include <vector>

#include <bb3/history/chunk_file.h>
#include <bb3/history/detail_parts.h>

namespace eez {
namespace history {

struct TimeRange {
    double from;
    double to;
};

struct Samples {
    // of the first one: UTC, seconds since 1970, or the position in a recording
    double time = 0;
    // seconds, on the clock of BB3+ if the sync pulses tell it (sample_times.h), otherwise the one
    // of the stream
    double period = 0;
    // none is missing between them
    std::vector<float> values;
    // all the samples of the range with a value
    uint64_t numInRange = 0;
};

// The longest one of the parts without a missing sample, the newest maxCount samples of it: of the
// field in the parts of the detail, given in the order of their time. values is empty if there are none.
// False if a file can't be read.
bool readSamples(const std::vector<DetailPart> &parts, const FieldInfo &field, uint32_t maxCount, Samples &samples);

// See extendToSamples of history.h. getParts: the parts with the samples of the field in from <= time < to, false
// if they can't be read.
using GetParts = std::function<bool(double from, double to, std::vector<DetailPart> &parts)>;
bool extendToSamples(const GetParts &getParts, const FieldInfo &info, double period, bool before, bool after, TimeRange &range);

} // namespace history
} // namespace eez
