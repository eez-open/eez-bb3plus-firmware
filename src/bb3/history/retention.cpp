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
#include <numeric>

#include <bb3/history/retention.h>

namespace eez {
namespace history {

RetentionPlan planRetention(const std::vector<StoredFile> &files, const std::vector<RuleLimits> &rules, const DiskLimits &disk,
                            uint64_t otherSize, double now) {
    RetentionPlan plan;

    // the oldest first
    std::vector<size_t> order(files.size());
    std::iota(order.begin(), order.end(), (size_t)0);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return files[a].from < files[b].from; });

    std::vector<bool> deleted(files.size());
    uint64_t size = otherSize;
    uint64_t freed = 0;
    for (const auto &file : files) {
        size += file.size;
    }
    auto deleteFile = [&](size_t i) {
        plan.deleteFiles.push_back(i);
        deleted[i] = true;
        size -= files[i].size;
        freed += files[i].size;
    };

    for (const auto &rule : rules) {
        uint64_t ruleSize = 0;
        for (const auto &file : files) {
            if (file.source == rule.source && file.rule == rule.rule) {
                ruleSize += file.size;
            }
        }
        for (size_t i : order) {
            const StoredFile &file = files[i];
            if (file.source != rule.source || file.rule != rule.rule || file.isProtected) {
                continue;
            }
            if ((rule.keep > 0 && file.to < now - rule.keep) || (rule.maxSize > 0 && ruleSize > rule.maxSize)) {
                ruleSize -= file.size;
                deleteFile(i);
            }
        }
    }

    auto isOver = [&] {
        return size > disk.maxSize || (disk.free < disk.minFree && disk.minFree - disk.free > freed);
    };
    for (bool detail : { true, false }) {
        for (size_t i : order) {
            if (!isOver()) {
                break;
            }
            if (!deleted[i] && !files[i].isProtected && files[i].rule.empty() != detail) {
                deleteFile(i);
            }
        }
    }
    plan.isFull = isOver();
    return plan;
}

} // namespace history
} // namespace eez
