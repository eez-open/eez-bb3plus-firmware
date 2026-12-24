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

/* The longest part of a signal without a missing sample: of samples that are given one after
the other, or only counted if it is known that all of them have a value. */

#include <math.h>
#include <stdint.h>

namespace eez {
namespace analysis {

class LongestRun {
public:
    // The next samples, all of them have a value.
    void add(uint64_t count) {
        m_position += count;
        m_numValues += count;
        if (m_position - m_start > m_count) {
            m_first = m_start;
            m_count = m_position - m_start;
        }
    }

    // The next samples, NAN is a missing one.
    void add(const float *samples, uint64_t count) {
        uint64_t numValues = 0;
        for (uint64_t i = 0; i < count; i++) {
            if (!isnan(samples[i])) {
                numValues++;
                continue;
            }
            add(numValues);
            addMissing(1);
            numValues = 0;
        }
        add(numValues);
    }

    void addMissing(uint64_t count) {
        m_position += count;
        end();
    }

    // The next sample doesn't follow the last one.
    void end() {
        m_start = m_position;
    }

    // The samples given so far, and the ones of them with a value.
    uint64_t getPosition() const {
        return m_position;
    }
    uint64_t getNumValues() const {
        return m_numValues;
    }

    // The longest run, the first one of the same length: the number of its first sample.
    uint64_t getFirst() const {
        return m_first;
    }
    uint64_t getCount() const {
        return m_count;
    }

private:
    uint64_t m_position = 0;
    uint64_t m_numValues = 0;
    uint64_t m_start = 0;
    uint64_t m_first = 0;
    uint64_t m_count = 0;
};

} // namespace analysis
} // namespace eez
