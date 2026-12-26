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

#include <bb3/analysis/matched_samples.h>

#include <math.h>

#include <algorithm>

namespace eez {
namespace analysis {

// The ones with their middle in from <= time < the end of the block, before the block the first one of it.
static void matchBlock(const SampleBlock &block, double from, const history::Samples &times, std::vector<float> &values) {
    if (block.count == 0) {
        return;
    }
    // the first one with its middle at the time or after it
    auto getIndex = [&](double time) {
        return (size_t)std::clamp(ceil((time - times.time) / times.period - 0.5), 0.0, (double)values.size());
    };
    size_t end = getIndex(block.time + (double)block.count * block.period);
    for (size_t i = getIndex(from); i < end; i++) {
        double time = times.time + ((double)i + 0.5) * times.period;
        double index = floor((time - block.time) / block.period);
        values[i] = block.values[(size_t)std::clamp(index, 0.0, (double)block.count - 1)];
    }
}

std::vector<float> matchSamples(const history::Samples &samples, const history::Samples &times) {
    std::vector<float> values(times.values.size(), NAN);
    matchBlock({ samples.values.data(), samples.values.size(), samples.time, samples.period, true }, samples.time, times, values);
    return values;
}

bool matchSamples(SampleReader &samples, const history::Samples &times, std::vector<float> &values) {
    values.assign(times.values.size(), NAN);
    double end = 0;
    bool ok = samples.read([&](const SampleBlock &block) {
        // the times are corrected, so there can be a bit of time between two blocks without a gap
        matchBlock(block, block.isAfterGap ? block.time : std::min(block.time, end), times, values);
        end = block.time + (double)block.count * block.period;
        return true;
    });
    if (!ok) {
        std::fill(values.begin(), values.end(), NAN);
    }
    return ok;
}

} // namespace analysis
} // namespace eez
