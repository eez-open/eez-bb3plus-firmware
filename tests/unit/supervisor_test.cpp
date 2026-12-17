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

// Unit tests of the SYSMCU supervisor (src/supervisor.c of
// eez-bb3plus-sysmcu-firmware in this repository): the
// power off sequence and the reset of the modules when the host is lost.

#include <stdint.h>

#include <vector>

#include "test.h"

#include "supervisor.h"
#include "sysmcu_protocol.h"

namespace {

struct Action {
    uint32_t time;
    uint32_t action;
};

// SYSMCU and the host in a simulated time of 1 ms steps
struct Simulation {
    supervisor_t s;
    supervisor_inputs_t inputs;
    uint32_t start;
    uint32_t now;

    // the host sends a frame every 17 ms with these flags
    bool hostRuns = false;
    uint32_t hostFlags = 0;

    std::vector<Action> actions;

    // started close to the overflow of the tick
    explicit Simulation(bool hasLed = true, uint32_t startTick = 0xFFFFF000u) {
        inputs = {};
        inputs.has_cm5_led = hasLed;
        inputs.cm5_led = true;
        inputs.power_can_be_cut = true;
        start = now = startTick;
        supervisor_init(&s, now);
    }

    uint32_t time() const {
        return now - start;
    }

    void run(uint32_t ms) {
        for (uint32_t i = 0; i < ms; i++) {
            now++;
            if (hostRuns && time() % 17 == 0) {
                supervisor_on_frame(&s, true, hostFlags, &inputs, now);
            }
            uint32_t result = supervisor_tick(&s, &inputs, now);
            for (uint32_t bit = 1; bit; bit <<= 1) {
                if (result & bit) {
                    actions.push_back({ time(), bit });
                }
            }
        }
    }

    // a host that runs as usual
    void runHost(uint32_t ms = 2000) {
        hostRuns = true;
        hostFlags = SYSMCU_HOST_WATCHDOG;
        run(ms);
    }

    // the time of the action, -1 if it was not done
    int when(uint32_t action) const {
        for (const Action &a : actions) {
            if (a.action == action) {
                return (int)a.time;
            }
        }
        return -1;
    }

    int count(uint32_t action) const {
        int n = 0;
        for (const Action &a : actions) {
            n += a.action == action;
        }
        return n;
    }
};

// t is within [from, to]
bool within(int t, uint32_t from, uint32_t to) {
    return t >= (int)from && t <= (int)to;
}

} // namespace

TEST(supervisor_idle) {
    Simulation sim;
    sim.run(60000);
    CHECK(sim.actions.empty());
    sim.runHost(60000);
    CHECK(sim.actions.empty());
    CHECK(!supervisor_is_power_off(&sim.s));
}

// ---------------------------------------------------------------- watchdog

TEST(supervisor_host_lost) {
    Simulation sim;
    sim.runHost();
    uint32_t lost = sim.time();
    sim.hostRuns = false;
    sim.run(20000);
    CHECK(sim.count(SUPERVISOR_ACTION_RESET_MODULES) == 1);
    CHECK(within(sim.when(SUPERVISOR_ACTION_RESET_MODULES), lost + SUPERVISOR_HOST_LOST_MS - 20, lost + SUPERVISOR_HOST_LOST_MS + 5));
    CHECK(sim.s.host_lost_count == 1);
    CHECK(sim.actions.size() == 1);

    // again after the host ran again
    sim.actions.clear();
    sim.runHost();
    sim.hostRuns = false;
    sim.run(20000);
    CHECK(sim.count(SUPERVISOR_ACTION_RESET_MODULES) == 1);
    CHECK(sim.s.host_lost_count == 2);
}

TEST(supervisor_watchdog_not_enabled) {
    Simulation sim;
    sim.hostRuns = true;
    sim.run(5000);
    sim.hostRuns = false;
    sim.run(20000);
    CHECK(sim.actions.empty());
}

TEST(supervisor_restart_after_crash) {
    // the new BB3+ sends frames without the watchdog until it has booted, so
    // the modules aren't reset while it boots them
    Simulation sim;
    sim.runHost();
    sim.hostRuns = false;
    sim.run(3000);
    sim.hostRuns = true;
    sim.hostFlags = 0;
    sim.run(20); // one frame, then nothing while it boots
    sim.hostRuns = false;
    sim.run(15000);
    CHECK(sim.actions.empty());
    sim.runHost();
    CHECK(sim.actions.empty());
}

TEST(supervisor_watchdog_needs_frames_in_a_row) {
    Simulation sim;
    sim.hostRuns = true;
    sim.hostFlags = SYSMCU_HOST_WATCHDOG;
    sim.run(200); // fewer than SUPERVISOR_WATCHDOG_ARM_FRAMES
    sim.hostRuns = false;
    sim.run(10000);
    CHECK(sim.actions.empty());
}

TEST(supervisor_short_gaps) {
    Simulation sim;
    sim.runHost();
    for (int i = 0; i < 10; i++) {
        sim.hostRuns = false;
        sim.run(SUPERVISOR_HOST_LOST_MS - 100);
        sim.hostRuns = true;
        sim.run(100);
    }
    CHECK(sim.actions.empty());
}

TEST(supervisor_firmware_update_frames_keep_the_host_alive) {
    Simulation sim;
    sim.runHost();
    sim.hostRuns = false;
    for (int i = 0; i < 100; i++) {
        sim.run(500);
        supervisor_on_frame(&sim.s, false, 0xFFFFFFFF, &sim.inputs, sim.now);
    }
    CHECK(sim.actions.empty());
    sim.run(10000);
    CHECK(sim.count(SUPERVISOR_ACTION_RESET_MODULES) == 1);
}

// --------------------------------------------------------------- power off

TEST(supervisor_power_off) {
    Simulation sim;
    sim.runHost();

    uint32_t request = sim.time();
    sim.inputs.power_switch_off = true;
    sim.run(100);
    CHECK(supervisor_is_power_off(&sim.s));
    // no beep until the CM5 has shut down
    CHECK(sim.count(SUPERVISOR_ACTION_BEEP) == 0);

    // BB3+ takes it, ends, Linux runs for 4 s, the CM5 switches off
    sim.hostFlags = SYSMCU_HOST_POWER_OFF;
    sim.run(500);
    sim.hostRuns = false;
    sim.run(4000);
    uint32_t off = sim.time();
    sim.inputs.cm5_led = false;
    sim.run(5000);

    CHECK(within(sim.when(SUPERVISOR_ACTION_CUT_POWER), off + SUPERVISOR_CM5_OFF_MS, off + SUPERVISOR_CM5_OFF_MS + 5));
    CHECK(sim.count(SUPERVISOR_ACTION_CUT_POWER) == 1);
    CHECK(sim.count(SUPERVISOR_ACTION_BEEP) == 1);
    CHECK(sim.when(SUPERVISOR_ACTION_BEEP) == sim.when(SUPERVISOR_ACTION_CUT_POWER));
    CHECK(sim.count(SUPERVISOR_ACTION_PRESS_CM5_BUTTON) == 0);
    CHECK(sim.count(SUPERVISOR_ACTION_RESET_MODULES) == 0);
    CHECK(sim.time() - request < SUPERVISOR_POWER_OFF_TIMEOUT_MS);
}

TEST(supervisor_power_off_by_the_host) {
    Simulation sim;
    sim.runHost();
    sim.hostFlags = SYSMCU_HOST_POWER_OFF;
    sim.run(100);
    CHECK(supervisor_is_power_off(&sim.s));
    sim.hostRuns = false;
    sim.run(3000);

    // the user also switches the power switch OFF: no hurry
    sim.inputs.power_switch_off = true;
    sim.run(3000);
    CHECK(sim.actions.empty());

    sim.inputs.cm5_led = false;
    sim.run(2000);
    CHECK(sim.count(SUPERVISOR_ACTION_CUT_POWER) == 1);
    CHECK(sim.when(SUPERVISOR_ACTION_BEEP) == sim.when(SUPERVISOR_ACTION_CUT_POWER));
}

TEST(supervisor_linux_hangs) {
    Simulation sim;
    sim.runHost();
    uint32_t request = sim.time();
    sim.inputs.power_switch_off = true;
    sim.run(100);
    sim.hostFlags = SYSMCU_HOST_POWER_OFF;
    sim.run(100);
    sim.hostRuns = false;
    sim.run(60000);
    CHECK(within(sim.when(SUPERVISOR_ACTION_CUT_POWER), request + SUPERVISOR_POWER_OFF_TIMEOUT_MS, request + SUPERVISOR_POWER_OFF_TIMEOUT_MS + 5));
    CHECK(sim.count(SUPERVISOR_ACTION_PRESS_CM5_BUTTON) == 0);
    // the CM5 may still run
    CHECK(sim.count(SUPERVISOR_ACTION_BEEP) == 0);
}

TEST(supervisor_bb3_hangs) {
    // frames come, but the request isn't taken
    Simulation sim;
    sim.runHost();
    uint32_t request = sim.time();
    sim.inputs.power_switch_off = true;
    sim.run(60000);
    CHECK(within(sim.when(SUPERVISOR_ACTION_PRESS_CM5_BUTTON), request + SUPERVISOR_TAKE_REQUEST_MS, request + SUPERVISOR_TAKE_REQUEST_MS + 5));
    CHECK(sim.count(SUPERVISOR_ACTION_PRESS_CM5_BUTTON) == 1);
    CHECK(within(sim.when(SUPERVISOR_ACTION_CUT_POWER), request + SUPERVISOR_POWER_OFF_TIMEOUT_MS, request + SUPERVISOR_POWER_OFF_TIMEOUT_MS + 5));
}

TEST(supervisor_bb3_does_not_run) {
    Simulation sim;
    sim.runHost();
    sim.hostFlags = 0;
    sim.run(100);
    sim.hostRuns = false;
    sim.run(60000);
    CHECK(sim.actions.empty());

    uint32_t request = sim.time();
    sim.inputs.power_switch_off = true;
    sim.run(5000);
    CHECK(within(sim.when(SUPERVISOR_ACTION_PRESS_CM5_BUTTON), request + SUPERVISOR_PRESS_BUTTON_MS, request + SUPERVISOR_PRESS_BUTTON_MS + 5));
    sim.inputs.cm5_led = false;
    sim.run(2000);
    CHECK(sim.count(SUPERVISOR_ACTION_CUT_POWER) == 1);
}

TEST(supervisor_bb3_crashes_during_power_off) {
    // it has taken the request, the modules are still reset
    Simulation sim;
    sim.runHost();
    sim.inputs.power_switch_off = true;
    sim.run(50);
    sim.hostRuns = false;
    sim.run(10000);
    CHECK(sim.count(SUPERVISOR_ACTION_RESET_MODULES) == 1);
    CHECK(sim.count(SUPERVISOR_ACTION_PRESS_CM5_BUTTON) == 1);
}

TEST(supervisor_cm5_is_already_off) {
    // shut down from the desktop: the button isn't pressed, it would switch
    // the CM5 on
    Simulation sim;
    sim.runHost();
    sim.hostFlags = 0;
    sim.run(100);
    sim.hostRuns = false;
    sim.inputs.cm5_led = false;
    sim.run(60000);
    CHECK(sim.actions.empty());
    uint32_t request = sim.time();
    sim.inputs.power_switch_off = true;
    sim.run(10000);
    CHECK(sim.count(SUPERVISOR_ACTION_PRESS_CM5_BUTTON) == 0);
    CHECK(within(sim.when(SUPERVISOR_ACTION_CUT_POWER), request, request + 5));
    CHECK(sim.when(SUPERVISOR_ACTION_BEEP) == sim.when(SUPERVISOR_ACTION_CUT_POWER));
}

TEST(supervisor_cm5_is_off_without_bb3) {
    // BB3+ never ran (not installed, or Linux shut down before it started):
    // the LED alone says that the CM5 is off
    Simulation sim;
    sim.run(SUPERVISOR_STARTUP_MS + 3000);
    sim.inputs.cm5_led = false;
    sim.run(60000);
    CHECK(sim.actions.empty());
    uint32_t request = sim.time();
    sim.inputs.power_switch_off = true;
    sim.run(10000);
    CHECK(sim.count(SUPERVISOR_ACTION_PRESS_CM5_BUTTON) == 0);
    CHECK(within(sim.when(SUPERVISOR_ACTION_CUT_POWER), request, request + 5));
}

TEST(supervisor_cm5_goes_off_without_bb3) {
    // Linux runs without BB3+: the button powers it off, the power is cut when
    // the LED goes off, not at the timeout
    Simulation sim;
    sim.run(SUPERVISOR_STARTUP_MS + 60000);
    uint32_t request = sim.time();
    sim.inputs.power_switch_off = true;
    sim.run(SUPERVISOR_PRESS_BUTTON_MS + 4000);
    CHECK(within(sim.when(SUPERVISOR_ACTION_PRESS_CM5_BUTTON), request + SUPERVISOR_PRESS_BUTTON_MS, request + SUPERVISOR_PRESS_BUTTON_MS + 5));
    CHECK(sim.count(SUPERVISOR_ACTION_CUT_POWER) == 0);
    uint32_t off = sim.time();
    sim.inputs.cm5_led = false;
    sim.run(5000);
    CHECK(within(sim.when(SUPERVISOR_ACTION_CUT_POWER), off + SUPERVISOR_CM5_OFF_MS, off + SUPERVISOR_CM5_OFF_MS + 5));
    CHECK(sim.count(SUPERVISOR_ACTION_CUT_POWER) == 1);
}

TEST(supervisor_switch_off_at_startup) {
    // r1B2: nothing says if the CM5 runs, it has only just started
    Simulation sim(false);
    sim.inputs.power_switch_off = true;
    sim.run(10);
    CHECK(within(sim.when(SUPERVISOR_ACTION_CUT_POWER), 0, 5));
    CHECK(sim.count(SUPERVISOR_ACTION_BEEP) == 0);
}

TEST(supervisor_switch_off_at_startup_cm5_runs) {
    // the LED says the CM5 runs: it is shut down, not cut off
    Simulation sim;
    sim.inputs.power_switch_off = true;
    sim.run(SUPERVISOR_PRESS_BUTTON_MS + 1000);
    CHECK(supervisor_is_power_off(&sim.s));
    CHECK(sim.count(SUPERVISOR_ACTION_BEEP) == 0);
    CHECK(sim.count(SUPERVISOR_ACTION_CUT_POWER) == 0);
    CHECK(within(sim.when(SUPERVISOR_ACTION_PRESS_CM5_BUTTON), SUPERVISOR_PRESS_BUTTON_MS, SUPERVISOR_PRESS_BUTTON_MS + 5));
    uint32_t off = sim.time();
    sim.inputs.cm5_led = false;
    sim.run(5000);
    CHECK(within(sim.when(SUPERVISOR_ACTION_CUT_POWER), off + SUPERVISOR_CM5_OFF_MS, off + SUPERVISOR_CM5_OFF_MS + 5));
    CHECK(sim.when(SUPERVISOR_ACTION_BEEP) == sim.when(SUPERVISOR_ACTION_CUT_POWER));
}

TEST(supervisor_switch_off_at_startup_cm5_not_started) {
    // the CM5 hasn't switched its LED on yet
    Simulation sim;
    sim.inputs.cm5_led = false;
    sim.inputs.power_switch_off = true;
    sim.run(5000);
    CHECK(within(sim.when(SUPERVISOR_ACTION_CUT_POWER), SUPERVISOR_CM5_OFF_MS, SUPERVISOR_CM5_OFF_MS + 5));
    CHECK(sim.count(SUPERVISOR_ACTION_PRESS_CM5_BUTTON) == 0);
}

TEST(supervisor_switch_off_while_linux_boots) {
    Simulation sim;
    sim.run(SUPERVISOR_STARTUP_MS + 3000);
    uint32_t request = sim.time();
    sim.inputs.power_switch_off = true;
    sim.run(60000);
    CHECK(sim.count(SUPERVISOR_ACTION_PRESS_CM5_BUTTON) == 1);
    CHECK(within(sim.when(SUPERVISOR_ACTION_CUT_POWER), request + SUPERVISOR_POWER_OFF_TIMEOUT_MS, request + SUPERVISOR_POWER_OFF_TIMEOUT_MS + 5));
}

TEST(supervisor_switch_again) {
    Simulation sim;
    sim.runHost();
    sim.inputs.power_switch_off = true;
    sim.run(1000);
    sim.inputs.power_switch_off = false;
    sim.run(500);
    CHECK(sim.count(SUPERVISOR_ACTION_CUT_POWER) == 0);
    uint32_t again = sim.time();
    sim.inputs.power_switch_off = true;
    sim.run(100);
    CHECK(within(sim.when(SUPERVISOR_ACTION_CUT_POWER), again, again + 5));
    // the CM5 still runs
    CHECK(sim.count(SUPERVISOR_ACTION_BEEP) == 0);
}

TEST(supervisor_switch_on_again_does_not_cancel) {
    Simulation sim;
    sim.runHost();
    sim.inputs.power_switch_off = true;
    sim.run(1000);
    sim.inputs.power_switch_off = false;
    sim.hostFlags = SYSMCU_HOST_POWER_OFF;
    sim.run(500);
    sim.hostRuns = false;
    sim.inputs.cm5_led = false;
    sim.run(3000);
    CHECK(sim.count(SUPERVISOR_ACTION_CUT_POWER) == 1);
}

TEST(supervisor_without_led) {
    Simulation sim(false);
    sim.runHost();
    sim.inputs.power_switch_off = true;
    sim.run(100);
    sim.inputs.power_switch_off = false; // a button
    sim.hostFlags = SYSMCU_HOST_POWER_OFF;
    sim.run(500);
    uint32_t last = sim.time();
    sim.hostRuns = false;
    sim.run(60000);
    CHECK(within(sim.when(SUPERVISOR_ACTION_CUT_POWER), last + SUPERVISOR_CM5_OFF_NO_LED_MS - 20, last + SUPERVISOR_CM5_OFF_NO_LED_MS + 5));
}

TEST(supervisor_led_used_for_something_else) {
    // Linux blinks the LED: it says nothing, the power isn't cut while the LED
    // is off and Linux still runs
    Simulation sim;
    sim.hostRuns = true;
    sim.hostFlags = SYSMCU_HOST_WATCHDOG;
    for (int i = 0; i < 10; i++) {
        sim.run(500);
        sim.inputs.cm5_led = !sim.inputs.cm5_led;
    }
    uint32_t request = sim.time();
    sim.inputs.power_switch_off = true;
    sim.run(100);
    sim.hostFlags = SYSMCU_HOST_POWER_OFF;
    sim.run(100);
    uint32_t last = sim.time();
    sim.hostRuns = false;
    sim.inputs.cm5_led = false;
    sim.run(60000);
    CHECK(within(sim.when(SUPERVISOR_ACTION_CUT_POWER), last + SUPERVISOR_CM5_OFF_NO_LED_MS - 20, last + SUPERVISOR_CM5_OFF_NO_LED_MS + 5));
    CHECK(sim.time() > request);
}

// ----------------------------------------------------------------- standby

// Shutdown in BB3+, the power switch stays ON (r1B3) or the test jumper is
// inserted (r1B1, r1B2).
static void shutdownWithSwitchOn(Simulation &sim) {
    sim.runHost();
    sim.inputs.power_can_be_cut = false;
    sim.hostFlags = SYSMCU_HOST_POWER_OFF;
    sim.run(100);
    sim.hostRuns = false;
    sim.run(3000);
    sim.inputs.cm5_led = false;
    sim.run(2000);
}

TEST(supervisor_standby_then_switch_off) {
    Simulation sim;
    shutdownWithSwitchOn(sim);
    CHECK(sim.count(SUPERVISOR_ACTION_STANDBY) == 1);
    CHECK(sim.count(SUPERVISOR_ACTION_CUT_POWER) == 0);
    CHECK(sim.count(SUPERVISOR_ACTION_BEEP) == 0);
    sim.run(600000);
    CHECK(sim.actions.size() == 1);

    uint32_t off = sim.time();
    sim.inputs.power_switch_off = true;
    sim.inputs.power_can_be_cut = true;
    sim.run(100);
    CHECK(within(sim.when(SUPERVISOR_ACTION_CUT_POWER), off, off + 5));
    CHECK(sim.count(SUPERVISOR_ACTION_CUT_POWER) == 1);
    CHECK(sim.when(SUPERVISOR_ACTION_BEEP) == sim.when(SUPERVISOR_ACTION_CUT_POWER));
}

TEST(supervisor_standby_restart) {
    Simulation sim;
    sim.inputs.encoder_pressed = true; // still pressed from before: not a request
    shutdownWithSwitchOn(sim);
    sim.run(1000);
    CHECK(sim.count(SUPERVISOR_ACTION_RESTART) == 0);
    sim.inputs.encoder_pressed = false;
    sim.run(100);
    CHECK(sim.count(SUPERVISOR_ACTION_RESTART) == 0);
    sim.inputs.encoder_pressed = true;
    sim.run(1000);
    CHECK(sim.count(SUPERVISOR_ACTION_RESTART) == 1);
    CHECK(sim.count(SUPERVISOR_ACTION_CUT_POWER) == 0);
}

TEST(supervisor_encoder_does_nothing_without_standby) {
    Simulation sim;
    sim.runHost();
    for (int i = 0; i < 10; i++) {
        sim.inputs.encoder_pressed = !sim.inputs.encoder_pressed;
        sim.run(200);
    }
    CHECK(sim.actions.empty());
}

TEST(supervisor_button_still_pressed) {
    // r1B2: the button is held longer than the power off takes
    Simulation sim(false);
    sim.runHost();
    sim.inputs.power_switch_off = true;
    sim.inputs.power_can_be_cut = false;
    sim.run(100);
    sim.hostFlags = SYSMCU_HOST_POWER_OFF;
    sim.run(100);
    sim.hostRuns = false;
    sim.run(20000);
    CHECK(sim.count(SUPERVISOR_ACTION_STANDBY) == 1);
    sim.inputs.power_switch_off = false;
    sim.inputs.power_can_be_cut = true;
    sim.run(100);
    CHECK(sim.count(SUPERVISOR_ACTION_CUT_POWER) == 1);
}

TEST(supervisor_switch_on_again_goes_to_standby) {
    Simulation sim;
    sim.runHost();
    sim.inputs.power_switch_off = true;
    sim.run(1000);
    sim.inputs.power_switch_off = false;
    sim.inputs.power_can_be_cut = false;
    sim.hostFlags = SYSMCU_HOST_POWER_OFF;
    sim.run(500);
    sim.hostRuns = false;
    sim.inputs.cm5_led = false;
    sim.run(3000);
    CHECK(sim.count(SUPERVISOR_ACTION_STANDBY) == 1);
    CHECK(sim.count(SUPERVISOR_ACTION_CUT_POWER) == 0);
}
