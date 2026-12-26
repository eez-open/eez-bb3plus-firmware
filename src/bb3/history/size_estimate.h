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

// How big the files of the history are: when a new file of the detail is started, and how much
// space the rules (rule.h) need.

#include <stdint.h>

#include <algorithm>
#include <vector>

#include <bb3/history/rule.h>

namespace eez {
namespace history {

// The samples are written to the disk this often, seconds.
static const double WRITE_PERIOD = 10;

// a new detail file, sooner if the rule keeps only a little: whole files are
// deleted
static const double MAX_DETAIL_FILE_TIME = 3600;
#if defined(__EMSCRIPTEN__)
static const uint64_t MAX_DETAIL_FILE_SIZE = 4 * 1024 * 1024;
#else
static const uint64_t MAX_DETAIL_FILE_SIZE = 64 * 1024 * 1024;
#endif

// The finished files of long samples (MIN_RANGE_PERIOD) are small, they are merged (mergeDetailFiles) up to this.
static const double MAX_MERGED_FILE_TIME = 86400;
static const uint64_t MAX_MERGED_FILE_SIZE = std::min<uint64_t>(MAX_DETAIL_FILE_SIZE, 8 * 1024 * 1024);

// When a file of the rule is finished: it is this old (seconds) or this big.
struct DetailFileLimits {
    double time;
    uint64_t size;
    // the limits of a merged file, 0: they are not merged
    double mergedTime;
    uint64_t mergedSize;
};
DetailFileLimits getDetailFileLimits(const Rule &rule);

// The most the detail of the rule has on the disk (bytes) if it is recorded all the time,
// INFINITY: there is no limit. periods: of the samples of each field it records, seconds.
double estimateDetailSize(const Rule &rule, const std::vector<double> &periods);

} // namespace history
} // namespace eez
