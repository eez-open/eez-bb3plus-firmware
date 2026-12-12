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

/*
 * Unit tests of the AC power sequence of the modules
 * (eez-bb3plus-sysmcu-firmware/src/ac_power.c, the code of the SYSMCU firmware
 * that the BB3+ simulator also compiles).
 */

#include <stdint.h>

#include "test.h"

#include "../../eez-bb3plus-sysmcu-firmware/src/ac_power.h"

namespace {

const uint8_t SSTART = AC_POWER_SSTART;
const uint8_t DIRECT = AC_POWER_DIRECT;
const uint8_t BOTH = AC_POWER_SSTART | AC_POWER_DIRECT;

// The output changes, ticked every ms: a change is checked against the
// expected output and time. PWR_DIRECT never changes while PWR_SSTART is off.
struct Simulation {
    ac_power_t acPower;
    uint32_t now = 1000;

    Simulation() {
        ac_power_init(&acPower);
    }

    // ticks until the output changes, at most maxMs; returns the time it took
    uint32_t nextChange(uint32_t maxMs) {
        uint32_t start = now;
        uint8_t before = acPower.output;
        while (now - start <= maxMs) {
            if (ac_power_tick(&acPower, now)) {
                uint8_t after = acPower.output;
                if (((before ^ after) & DIRECT) && !((before & after) & SSTART)) {
                    FAIL("PWR_DIRECT switched without PWR_SSTART: 0x%02X -> 0x%02X", before, after);
                }
                return now - start;
            }
            now++;
        }
        FAIL("no change within %u ms", (unsigned)maxMs);
        return maxMs;
    }

    // ticks for so long, the output must not change
    void noChange(uint32_t ms) {
        for (uint32_t i = 0; i < ms; i++) {
            if (ac_power_tick(&acPower, now)) {
                FAIL("unexpected change to 0x%02X", acPower.output);
                return;
            }
            now++;
        }
    }

    void switchOn() {
        CHECK_EQ(nextChange(0), 0);
        CHECK_EQ(acPower.output, SSTART);
        CHECK_EQ(nextChange(1000), AC_POWER_ON_SSTART_MS);
        CHECK_EQ(acPower.output, BOTH);
        CHECK_EQ(nextChange(1000), AC_POWER_ON_DIRECT_MS);
        CHECK_EQ(acPower.output, DIRECT);
    }

    void switchOff() {
        CHECK_EQ(nextChange(0), 0);
        CHECK_EQ(acPower.output, BOTH);
        CHECK_EQ(nextChange(1000), AC_POWER_OFF_SSTART_MS);
        CHECK_EQ(acPower.output, SSTART);
        CHECK_EQ(nextChange(1000), AC_POWER_OFF_DIRECT_MS);
        CHECK_EQ(acPower.output, 0);
    }
};

} // namespace

TEST(ac_power_starts_off) {
    Simulation sim;
    CHECK_EQ(sim.acPower.output, 0);
    CHECK(!ac_power_is_on(&sim.acPower));
    CHECK(!ac_power_busy(&sim.acPower));
    sim.noChange(5000);
}

TEST(ac_power_on_and_off_sequences) {
    Simulation sim;

    ac_power_request(&sim.acPower, true);
    sim.switchOn();
    CHECK(ac_power_is_on(&sim.acPower));
    CHECK(!ac_power_busy(&sim.acPower));
    sim.noChange(5000);

    ac_power_request(&sim.acPower, false);
    sim.switchOff();
    CHECK(!ac_power_is_on(&sim.acPower));
    CHECK(!ac_power_busy(&sim.acPower));
    sim.noChange(5000);
}

TEST(ac_power_busy_while_switching) {
    Simulation sim;

    ac_power_request(&sim.acPower, true);
    ac_power_tick(&sim.acPower, sim.now);
    CHECK(ac_power_busy(&sim.acPower));
    CHECK(!ac_power_is_on(&sim.acPower));
}

TEST(ac_power_off_request_while_switching_on_finishes_the_soft_start) {
    Simulation sim;

    ac_power_request(&sim.acPower, true);
    CHECK_EQ(sim.nextChange(0), 0);
    sim.noChange(300);
    ac_power_request(&sim.acPower, false);

    CHECK_EQ(sim.nextChange(1000), AC_POWER_ON_SSTART_MS - 300);
    CHECK_EQ(sim.acPower.output, BOTH);
    CHECK_EQ(sim.nextChange(1000), AC_POWER_ON_DIRECT_MS);
    CHECK_EQ(sim.acPower.output, DIRECT);
    sim.switchOff();
}

TEST(ac_power_on_request_while_switching_off_switches_on_again) {
    Simulation sim;

    ac_power_request(&sim.acPower, true);
    sim.switchOn();

    ac_power_request(&sim.acPower, false);
    CHECK_EQ(sim.nextChange(0), 0);
    ac_power_request(&sim.acPower, true);
    CHECK_EQ(sim.nextChange(1000), AC_POWER_OFF_SSTART_MS);
    CHECK_EQ(sim.nextChange(1000), AC_POWER_OFF_DIRECT_MS);
    CHECK_EQ(sim.acPower.output, 0);
    sim.switchOn();
}

TEST(ac_power_hold_delays_the_next_step) {
    Simulation sim;

    ac_power_request(&sim.acPower, true);
    CHECK_EQ(sim.nextChange(0), 0);

    // the relay driver has the output 200 ms later: the step counts from then
    for (int i = 0; i < 200; i++) {
        ac_power_hold(&sim.acPower, sim.now);
        sim.now++;
    }
    uint32_t written = sim.now - 1;
    sim.nextChange(1000);
    CHECK_EQ(sim.now - written, AC_POWER_ON_SSTART_MS);
    CHECK_EQ(sim.acPower.output, BOTH);
}
