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

// Makes the 1 s records of the summary from the readings of a field, or from the
// values computed from readings.

#include <stdint.h>

#include <vector>

#include <bb3/history/summary.h>

namespace eez {
namespace history {

class SummaryMaker {
public:
    explicit SummaryMaker(bool bits) : m_bits(bits) {
    }

    // Consecutive readings, NAN: not valid. time: of the start of the first one,
    // UTC = time + utcOffset. Without more readings before them the next call
    // goes on.
    void add(double time, double utcOffset, double period, const float *values, uint32_t count);

    // Moves the finished records to the end of records. A record is finished when
    // a reading of the next second comes, or when the time now (as in add) is
    // LATE_TIME after its end; with all, every record.
    void takeRecords(std::vector<TimedRecord> &records, double now, bool all = false);

    static constexpr double LATE_TIME = 2.0;

private:
    const bool m_bits;

    // the second being made: UTC and the offset it was started with
    bool m_open = false;
    int64_t m_second = 0;
    double m_utcOffset = 0;
    double m_sum = 0;
    float m_min = 0;
    float m_max = 0;
    uint8_t m_and = 0xFF;
    uint8_t m_or = 0;
    double m_validTime = 0;

    std::vector<TimedRecord> m_finished;

    void openSecond(int64_t second, double utcOffset);
    void closeSecond();
};

} // namespace history
} // namespace eez
