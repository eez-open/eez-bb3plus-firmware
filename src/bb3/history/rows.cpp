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

#include <math.h>

#include <algorithm>

#include <bb3/history/rows.h>

namespace eez {
namespace history {

// a point is as long as a row if it is shorter by less than this part of it
static const double LENGTH_TOLERANCE = 1e-3;
// A point goes on up to the next one if that starts later by at most this part of it: the
// times of the samples are corrected a bit all the time.
static const double MAX_GAP = 0.5;

std::vector<Record> getRows(const std::vector<DataPoint> &data, double start, double period, uint32_t count, bool bits) {
    std::vector<Record> rows(count, EMPTY_RECORD);
    for (size_t i = 0; i < data.size(); i++) {
        const DataPoint &point = data[i];
        // in rows from the start
        double from = (point.time - start) / period;
        double length = point.length / period;
        if (length < 1 - LENGTH_TOLERANCE) {
            double row = floor(from + length / 2);
            if (row >= 0 && row < count) {
                addRecord(rows[(size_t)row], point.record, bits);
            }
        } else if (point.record.validTime > 0) {
            if (i + 1 < data.size()) {
                double next = (data[i + 1].time - start) / period - from;
                if (next > length && next <= length * (1 + MAX_GAP)) {
                    length = next;
                }
            }
            double first = std::max(ceil(from - 0.5), 0.0);
            double end = std::min(ceil(from + length - 0.5), (double)count);
            for (double row = first; row < end; row++) {
                rows[(size_t)row] = point.record;
            }
        }
    }
    return rows;
}

} // namespace history
} // namespace eez
