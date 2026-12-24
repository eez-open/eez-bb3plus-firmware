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

#include <algorithm>
#include <tuple>

#include <bb3/history/detail_parts.h>

namespace eez {
namespace history {

struct Range {
    double from;
    double to;
};

std::vector<DetailPart> selectDetailParts(std::vector<DetailRun> runs, double from, double to) {
    std::sort(runs.begin(), runs.end(), [](const DetailRun &a, const DetailRun &b) {
        return std::tie(a.period, a.recordingId, a.from) < std::tie(b.period, b.recordingId, b.from);
    });

    std::vector<DetailPart> parts;
    std::vector<Range> free = { { from, to } };
    for (const auto &run : runs) {
        std::vector<Range> left;
        for (const auto &range : free) {
            double start = std::max(range.from, run.from);
            double end = std::min(range.to, run.to);
            // shorter than a sample: e.g. between two files of the faster samples
            if (end <= start || (end - start < run.period && !parts.empty())) {
                left.push_back(range);
                continue;
            }
            parts.push_back({ run.path, start, end, run.unwritten });
            if (start > range.from) {
                left.push_back({ range.from, start });
            }
            if (end < range.to) {
                left.push_back({ end, range.to });
            }
        }
        free = std::move(left);
    }
    std::sort(parts.begin(), parts.end(), [](const DetailPart &a, const DetailPart &b) { return a.from < b.from; });
    return parts;
}

} // namespace history
} // namespace eez
