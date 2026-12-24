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

// The changes of a set value of a module that are events of the history. A value that goes on
// changing (the function generator, a list, remote programming) must not fill it.

#include <math.h>
#include <stdint.h>

namespace eez {
namespace history {

class SetValueChanges {
public:
    // The events in a row, then there is one for each EVENT_PERIOD (seconds).
    static const int MAX_EVENTS = 60;
    static constexpr double EVENT_PERIOD = 10;

    // The new value and the time of the last change, and how many changes before it have no event.
    struct Change {
        double time;
        double value;
        uint32_t numBefore;
        // there was no value before it
        bool isFirst;
    };

    // storedValue: the value of the last event, NAN if there was none
    explicit SetValueChanges(double storedValue) : m_storedValue(storedValue) {
    }

    // The value at the time.
    void add(double value, double time);
    // Gives the change that is an event now, false if there is none. Called at most as often as events
    // can come. isLast: no more values come, so it doesn't wait.
    bool take(double now, bool isLast, Change &change);

private:
    double m_storedValue;
    double m_value = NAN;
    // since the last event, and the time of the last one
    uint32_t m_numChanges = 0;
    double m_time = 0;
    // The number of events there can be now, at m_creditTime.
    double m_credit = MAX_EVENTS;
    double m_creditTime = NAN;
};

} // namespace history
} // namespace eez
