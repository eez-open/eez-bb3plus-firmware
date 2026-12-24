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

// The records of the field history summary: the minimum, the maximum and the
// average of a field in a second, a minute or an hour.

#include <math.h>
#include <stdint.h>

namespace eez {
namespace history {

// As it is in the files (summary_file.h). A bit field (1 - 8 bits) has the AND
// of its values in min, the OR in max and avg NAN: a bit that changed is 0 in
// min and 1 in max.
struct Record {
    float min;
    float max;
    float avg;
    // seconds of the record with valid samples, 0: an empty record
    float validTime;
};
static_assert(sizeof(Record) == 16, "Record");

static const Record EMPTY_RECORD = { NAN, NAN, NAN, 0 };

// the levels of the summary: seconds in a record
static const int NUM_LEVELS = 3;
static const uint32_t LEVEL_PERIODS[NUM_LEVELS] = { 1, 60, 3600 };
static const uint32_t SECONDS_PER_DAY = 86400;

// the start of the period the time is in (also before 1970)
inline int64_t floorTime(int64_t time, int64_t period) {
    int64_t remainder = time % period;
    return time - (remainder < 0 ? remainder + period : remainder);
}

// Adds the record to the sum: of later or of earlier time, in any order.
inline void addRecord(Record &sum, const Record &record, bool bits) {
    if (!(record.validTime > 0)) {
        return;
    }
    if (!(sum.validTime > 0)) {
        sum = record;
        return;
    }
    if (bits) {
        sum.min = (float)((int)sum.min & (int)record.min);
        sum.max = (float)((int)sum.max | (int)record.max);
    } else {
        sum.min = fminf(sum.min, record.min);
        sum.max = fmaxf(sum.max, record.max);
        sum.avg = (float)(((double)sum.avg * sum.validTime + (double)record.avg * record.validTime) /
            ((double)sum.validTime + record.validTime));
    }
    sum.validTime += record.validTime;
}

// a record that starts at the time (UTC, seconds since 1970)
struct TimedRecord {
    int64_t time;
    Record record;
};

// The points a time range is read as.
struct PointRange {
    // a multiple of the period
    int64_t start;
    // seconds of a point, a multiple of the period of the level
    uint32_t period;
    uint32_t count;

    int64_t end() const {
        return start + (int64_t)count * period;
    }
};

// At most maxPoints points that cover from <= time < to, and the level they
// are made from: the one with the longest period that is enough.
inline PointRange getPointRange(int64_t from, int64_t to, uint32_t maxPoints, int &level) {
    PointRange range = { from, 1, 0 };
    if (to <= from || maxPoints == 0) {
        level = 0;
        return range;
    }
    int64_t period = (to - from + maxPoints - 1) / maxPoints;
    for (;;) {
        level = NUM_LEVELS - 1;
        while (LEVEL_PERIODS[level] > period) {
            level--;
        }
        int64_t levelPeriod = LEVEL_PERIODS[level];
        period = (period + levelPeriod - 1) / levelPeriod * levelPeriod;
        int64_t start = floorTime(from, period);
        int64_t count = (to - start + period - 1) / period;
        if (count <= maxPoints || maxPoints == 1) {
            // one point can't cover every range: the end is left out
            range.start = start;
            range.period = (uint32_t)period;
            range.count = (uint32_t)(count < maxPoints ? count : maxPoints);
            return range;
        }
        period += levelPeriod;
    }
}

// Makes the records of a longer period from the ones of a shorter.
class Rollup {
public:
    Rollup(uint32_t period = 1, bool bits = false) : m_period(period), m_bits(bits) {
    }

    // Adds a record. True if it is of another period than the ones before:
    // then finished is the record of them.
    bool add(const TimedRecord &record, TimedRecord &finished) {
        int64_t time = floorTime(record.time, m_period);
        bool result = time != m_current.time && take(finished);
        m_current.time = time;
        addRecord(m_current.record, record.record, m_bits);
        return result;
    }

    // The record not finished yet, false if it is empty.
    bool get(TimedRecord &record) const {
        record = m_current;
        return m_current.record.validTime > 0;
    }

    // The same, and starts with an empty one.
    bool take(TimedRecord &record) {
        bool result = get(record);
        m_current.record = EMPTY_RECORD;
        return result;
    }

private:
    uint32_t m_period;
    bool m_bits;
    TimedRecord m_current = { 0, EMPTY_RECORD };
};

} // namespace history
} // namespace eez
