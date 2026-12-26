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

// A record of the field history: the minimum, the maximum and the average of a field in some
// time, of one sample or of many.

#include <math.h>
#include <stdint.h>

namespace eez {
namespace history {

// As it is in the files (detail_file.h). A bit field (1 - 8 bits) has the AND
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

} // namespace history
} // namespace eez
