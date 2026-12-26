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

// Which samples of a field to read in a time range where more files have it: the ones of the rules
// and of the recordings can be of the same time.

#include <math.h>
#include <stdint.h>

#include <memory>
#include <string>
#include <vector>

#include <bb3/history/chunk_file.h>

namespace eez {
namespace history {

struct UnwrittenSamples;

// What a detail file has of a field.
struct DetailFileField {
    FieldInfo info;
    // UTC, seconds since 1970: of the first sample and of the end of the last one
    double from = 0;
    double to = 0;
    // of the shortest sample
    double period = 0;
    // every sample has the minimum and the maximum of its readings: of a bit field always
    bool hasRanges = false;
};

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
    // as DetailFileField::hasRanges
    bool hasRanges;
    // as in DetailPart
    std::shared_ptr<const UnwrittenSamples> unwritten = nullptr;
};

// Samples of this period are enough for points that can be made of samples up to maxPeriod: nothing of
// what the points show is lost, and there are fewer of them to read than of shorter ones.
inline bool isEnough(double period, bool hasRanges, double maxPeriod) {
    return hasRanges && period <= maxPeriod;
}

// The parts of from <= time < to, in the order of their time, without samples of the same time (a longer one can
// be over the ones next to it by less than a half of it). Where more
// runs have samples the longest ones that are enough (isEnough) are taken, then the shortest ones, the ones
// of a rule before the ones of a recording.
std::vector<DetailPart> selectDetailParts(std::vector<DetailRun> runs, double from, double to, double maxPeriod = 0);

// The times of from <= time < to that are not in the parts of selectDetailParts, only the ones longer than minLength.
struct MissingRange {
    double from;
    double to;
};
std::vector<MissingRange> getMissingRanges(const std::vector<DetailPart> &parts, double from, double to, double minLength);

} // namespace history
} // namespace eez
