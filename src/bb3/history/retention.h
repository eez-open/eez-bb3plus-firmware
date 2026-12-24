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

// What of the history is deleted so that it fits into its limits.

#include <stdint.h>

#include <string>
#include <vector>

namespace eez {
namespace history {

struct StoredFile {
    std::string path;
    std::string source;
    // the detail of the rule, empty: the summary of a day (three files)
    std::string rule;
    // UTC, seconds since 1970
    double from = 0;
    double to = 0;
    uint64_t size = 0;
    // in a protected range, or still written: never deleted
    bool isProtected = false;
};

// of the detail of a rule, 0: no limit
struct RuleLimits {
    std::string source;
    std::string rule;
    double keep = 0;
    uint64_t maxSize = 0;
};

struct DiskLimits {
    // the most the history can have
    uint64_t maxSize = UINT64_MAX;
    // the least that stays free on the disk, and what is free now
    uint64_t minFree = 0;
    uint64_t free = UINT64_MAX;
};

struct RetentionPlan {
    // indexes of the files, in the order to delete them
    std::vector<size_t> deleteFiles;
    // over the limits also without them: nothing more can be deleted
    bool isFull = false;
};

// 1. the detail that is over the limits of its rule, 2. while the history is
// over the limits of the disk: the oldest detail, 3. then the oldest summary.
// otherSize: of the files that are not in the list (the database).
RetentionPlan planRetention(const std::vector<StoredFile> &files, const std::vector<RuleLimits> &rules, const DiskLimits &disk,
                            uint64_t otherSize, double now);

} // namespace history
} // namespace eez
