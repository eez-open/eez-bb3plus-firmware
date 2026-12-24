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

#include <bb3/history/summary_maker.h>

namespace eez {
namespace history {

void SummaryMaker::openSecond(int64_t second, double utcOffset) {
    m_open = true;
    m_second = second;
    m_utcOffset = utcOffset;
    m_sum = 0;
    m_min = INFINITY;
    m_max = -INFINITY;
    m_and = 0xFF;
    m_or = 0;
    m_validTime = 0;
}

void SummaryMaker::closeSecond() {
    if (m_open && m_validTime > 0) {
        Record record;
        record.min = m_bits ? (float)m_and : m_min;
        record.max = m_bits ? (float)m_or : m_max;
        record.avg = m_bits ? NAN : (float)(m_sum / m_validTime);
        record.validTime = (float)m_validTime;
        m_finished.push_back({ m_second, record });
    }
    m_open = false;
}

void SummaryMaker::add(double time, double utcOffset, double period, const float *values, uint32_t count) {
    if (m_open && utcOffset != m_utcOffset) {
        // the clock was changed
        closeSecond();
    }

    uint32_t i = 0;
    while (i < count) {
        // a reading spans its period, its time is the middle
        double middle = time + ((double)i + 0.5) * period + utcOffset;
        int64_t second = (int64_t)floor(middle);
        // A sync pulse can move the time back a bit: the readings then stay
        // in the second already started.
        if (!m_open || second > m_second) {
            closeSecond();
            openSecond(second, utcOffset);
        }

        // the readings of this second
        double left = ceil((double)(m_second + 1) - middle >= 0 ? ((double)(m_second + 1) - middle) / period : 1.0);
        uint32_t end = left >= (double)(count - i) ? count : i + (left < 1 ? 1 : (uint32_t)left);

        uint32_t numValid = 0;
        double sum = 0;
        for (; i < end; i++) {
            float value = values[i];
            if (isnan(value)) {
                continue;
            }
            numValid++;
            if (m_bits) {
                m_and &= (uint8_t)value;
                m_or |= (uint8_t)value;
            } else {
                sum += value;
                if (value < m_min) {
                    m_min = value;
                }
                if (value > m_max) {
                    m_max = value;
                }
            }
        }
        m_sum += sum * period;
        m_validTime += (double)numValid * period;
    }
}

void SummaryMaker::takeRecords(std::vector<TimedRecord> &records, double now, bool all) {
    if (m_open && (all || now + m_utcOffset > (double)(m_second + 1) + LATE_TIME)) {
        closeSecond();
    }
    records.insert(records.end(), m_finished.begin(), m_finished.end());
    m_finished.clear();
}

} // namespace history
} // namespace eez
