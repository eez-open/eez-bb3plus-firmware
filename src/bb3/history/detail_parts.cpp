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

std::vector<DetailPart> selectDetailParts(std::vector<DetailRun> runs, double from, double to, double maxPeriod) {
    std::sort(runs.begin(), runs.end(), [&](const DetailRun &a, const DetailRun &b) {
        auto getOrder = [&](const DetailRun &run) {
            bool enough = isEnough(run.period, run.hasRanges, maxPeriod);
            return std::make_tuple(!enough, enough ? -run.period : run.period, run.recordingId, run.from);
        };
        return getOrder(a) < getOrder(b);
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
            // where another part is next to it a sample is in the one that has its middle
            DetailPart part = { run.path, start, end, run.unwritten };
            if (range.from > from && start == range.from) {
                part.firstMiddle = start;
                part.from = start - run.period;
            }
            if (range.to < to && end == range.to) {
                part.lastMiddle = end;
            }
            parts.push_back(part);
            if (start > range.from) {
                left.push_back({ range.from, start });
            }
            if (end < range.to) {
                left.push_back({ end, range.to });
            }
        }
        free = std::move(left);
    }
    std::sort(parts.begin(), parts.end(), [](const DetailPart &a, const DetailPart &b) { return a.to < b.to; });
    return parts;
}

std::vector<MissingRange> getMissingRanges(const std::vector<DetailPart> &parts, double from, double to, double minLength) {
    std::vector<MissingRange> missing;
    auto add = [&](double start, double end) {
        if (end - start > minLength) {
            missing.push_back({ start, end });
        }
    };
    double end = from;
    for (const auto &part : parts) {
        add(end, part.from);
        end = std::max(end, part.to);
    }
    add(end, to);
    return missing;
}

} // namespace history
} // namespace eez
