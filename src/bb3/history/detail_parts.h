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

// Which samples of a field to read in a time range where more files have it: the ones of a rule
// and of recordings can be of the same time.

#include <math.h>
#include <stdint.h>

#include <memory>
#include <string>
#include <vector>

namespace eez {
namespace history {

struct UnwrittenSamples;

// The samples of a detail file with from <= time < to.
struct DetailPart {
    std::string path;
    double from;
    double to;
    // the samples if they are not in a file yet
    std::shared_ptr<const UnwrittenSamples> unwritten = nullptr;
    // only the ones of them that have their middle in this range, both ends included
    double firstMiddle = -INFINITY;
    double lastMiddle = INFINITY;
};

// Consecutive samples of the field in a file.
struct DetailRun {
    std::string path;
    // 0: of a rule
    int64_t recordingId;
    double from;
    double to;
    double period;
    // as in DetailPart
    std::shared_ptr<const UnwrittenSamples> unwritten = nullptr;
};

// The parts of from <= time < to, in the order of their time and not of the same time. Where more
// runs have samples the ones with the shortest period are taken, the ones of a rule before the ones
// of a recording.
std::vector<DetailPart> selectDetailParts(std::vector<DetailRun> runs, double from, double to);

} // namespace history
} // namespace eez
