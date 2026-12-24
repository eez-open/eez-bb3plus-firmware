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

#include <vector>

#include <bb3/history/set_value_changes.h>

#include "test.h"

using eez::history::SetValueChanges;

static const double TICK = 0.1;

// A new value every 10 ms up to the time end, and the events of the ticks. The values are the times.
static std::vector<SetValueChanges::Change> change(SetValueChanges &changes, double &now, double end) {
    std::vector<SetValueChanges::Change> events;
    while (now < end) {
        for (int i = 1; i <= 10; i++) {
            changes.add(now + i * TICK / 10, now + i * TICK / 10);
        }
        now += TICK;
        SetValueChanges::Change event;
        if (changes.take(now, false, event)) {
            events.push_back(event);
        }
    }
    return events;
}

TEST(set_value_changes_first_value) {
    SetValueChanges::Change event;

    // never stored
    SetValueChanges changes(NAN);
    CHECK(!changes.take(1, false, event));
    changes.add(NAN, 2);
    CHECK(!changes.take(2, false, event));
    changes.add(5, 3);
    CHECK(changes.take(3.1, false, event));
    CHECK(event.isFirst && event.value == 5 && event.time == 3);
    CHECK_EQ(event.numBefore, 0);
    changes.add(5, 4);
    CHECK(!changes.take(4, false, event));
    changes.add(6, 5);
    CHECK(changes.take(5, false, event));
    CHECK(!event.isFirst && event.value == 6);

    // the value from before the restart
    SetValueChanges same(5);
    same.add(5, 1);
    CHECK(!same.take(1, false, event));
    SetValueChanges other(5);
    other.add(6, 1);
    CHECK(other.take(1, false, event));
    CHECK(!event.isFirst && event.value == 6);
}

TEST(set_value_changes_go_on) {
    SetValueChanges changes(0);
    double now = 1000;

    // a short sweep: an event for each tick
    auto events = change(changes, now, 1003);
    CHECK(events.size() >= 30 && events.size() <= 31);
    CHECK_EQ(events.back().numBefore, 9);

    // a function that runs for an hour: one for each period, no change is lost
    now = 5000;
    events = change(changes, now, 5000 + 3600);
    double expected = SetValueChanges::MAX_EVENTS + 3600 / SetValueChanges::EVENT_PERIOD;
    CHECK(events.size() > expected - 3 && events.size() < expected + 3);
    double numChanges = 0;
    for (const auto &event : events) {
        numChanges += 1 + event.numBefore;
    }

    // the last value has its event a bit later, with its own time
    double last = now;
    SetValueChanges::Change event;
    bool found = false;
    while (!found && now < last + 2 * SetValueChanges::EVENT_PERIOD) {
        now += TICK;
        found = changes.take(now, false, event);
    }
    CHECK(found && now <= last + SetValueChanges::EVENT_PERIOD + 2 * TICK);
    CHECK(fabs(event.time - last) < 1e-6 && event.value == event.time);
    numChanges += 1 + event.numBefore;
    CHECK(fabs(numChanges - 360000) <= 10);
    CHECK(!changes.take(now + 100, false, event));
}

TEST(set_value_changes_last) {
    SetValueChanges changes(0);
    double now = 1000;
    change(changes, now, 1030);
    changes.add(7, now);
    SetValueChanges::Change event;
    CHECK(!changes.take(now, false, event));
    // the module stops: it doesn't wait
    CHECK(changes.take(now, true, event));
    CHECK(event.value == 7 && event.time == now);
    CHECK(!changes.take(now, true, event));
}
