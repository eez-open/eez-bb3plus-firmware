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

#include <bb3/history/set_value_changes.h>

namespace eez {
namespace history {

void SetValueChanges::add(double value, double time) {
    if (isnan(value) || value == m_value) {
        return;
    }
    // the first value isn't a change if it is the one from before
    if (!isnan(m_value) || value != m_storedValue) {
        m_numChanges++;
        m_time = time;
    }
    m_value = value;
}

bool SetValueChanges::take(double now, bool isLast, Change &change) {
    if (!isnan(m_creditTime)) {
        m_credit = std::min(m_credit + (now - m_creditTime) / EVENT_PERIOD, (double)MAX_EVENTS);
    }
    m_creditTime = now;
    if (m_numChanges == 0 || (m_credit < 1 && !isLast)) {
        return false;
    }
    m_credit = std::max(m_credit - 1, 0.0);
    change = { m_time, m_value, m_numChanges - 1, isnan(m_storedValue) };
    m_storedValue = m_value;
    m_numChanges = 0;
    return true;
}

} // namespace history
} // namespace eez
