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

/* The minimum, the maximum and the mean of any part of many samples, for the drawing: of each
pixel of a chart without reading all of its samples. */

#include <math.h>
#include <stddef.h>

#include <algorithm>
#include <vector>

namespace eez {
namespace analysis {

// The values must not have a NAN and must stay where they are.
class Envelope {
public:
    struct Part {
        float min;
        float max;
        float mean;
    };

    Envelope() = default;
    Envelope(const float *values, size_t count) : m_values(values), m_count(count) {
        m_blocks.reserve(count / BLOCK_SIZE);
        for (size_t i = 0; i + BLOCK_SIZE <= count; i += BLOCK_SIZE) {
            Sum sum;
            sum.add(values + i, BLOCK_SIZE);
            m_blocks.push_back(sum);
        }
    }

    // of first <= i < end, at least one
    Part getPart(size_t first, size_t end) const {
        end = std::min(end, m_count);
        Sum sum;
        size_t count = end - first;
        size_t firstBlock = (first + BLOCK_SIZE - 1) / BLOCK_SIZE;
        size_t endBlock = end / BLOCK_SIZE;
        if (firstBlock < endBlock) {
            sum.add(m_values + first, firstBlock * BLOCK_SIZE - first);
            for (size_t i = firstBlock; i < endBlock; i++) {
                sum.add(m_blocks[i]);
            }
            first = endBlock * BLOCK_SIZE;
        }
        sum.add(m_values + first, end - first);
        return { sum.min, sum.max, (float)(sum.total / (double)count) };
    }

private:
    static const size_t BLOCK_SIZE = 64;

    struct Sum {
        float min = INFINITY;
        float max = -INFINITY;
        double total = 0;

        void add(const float *values, size_t count) {
            for (size_t i = 0; i < count; i++) {
                min = std::min(min, values[i]);
                max = std::max(max, values[i]);
                total += values[i];
            }
        }
        void add(const Sum &sum) {
            min = std::min(min, sum.min);
            max = std::max(max, sum.max);
            total += sum.total;
        }
    };

    const float *m_values = nullptr;
    size_t m_count = 0;
    std::vector<Sum> m_blocks;
};

} // namespace analysis
} // namespace eez
