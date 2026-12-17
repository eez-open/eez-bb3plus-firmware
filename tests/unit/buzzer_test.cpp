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
 * Unit tests of the buzzer patterns (eez-bb3plus-sysmcu-firmware/src/buzzer.c,
 * the code of the SYSMCU firmware that the BB3+ simulator also compiles).
 */

#include <stdint.h>

#include <string>

#include "test.h"

#include "../../eez-bb3plus-sysmcu-firmware/src/buzzer.h"
#include "../../eez-bb3plus-sysmcu-firmware/src/sysmcu_protocol.h"

static_assert(BUZZER_PATTERN_SIZE == SYSMCU_BUZZER_PATTERN_SIZE, "the pattern of the frame is the pattern of the buzzer");

namespace {

struct Simulation {
    buzzer_t buzzer;
    uint32_t now = 1000;

    Simulation() {
        buzzer_init(&buzzer);
    }

    // ticks every ms for so long, the state of each ms: '#' on, '.' off
    std::string run(uint32_t ms) {
        std::string states;
        for (uint32_t i = 0; i < ms; i++) {
            states += buzzer_tick(&buzzer, now) ? '#' : '.';
            now++;
        }
        return states;
    }
};

std::string repeat(char c, int n) {
    return std::string(n, c);
}

const uint16_t BEEP[BUZZER_PATTERN_SIZE] = { 5 };
const uint16_t TWO[BUZZER_PATTERN_SIZE] = { 3, 2, 4 };
const uint16_t NONE[BUZZER_PATTERN_SIZE] = {};

} // namespace

TEST(buzzer_is_silent_at_the_start) {
    Simulation sim;
    CHECK(sim.run(100) == repeat('.', 100));
}

TEST(buzzer_plays_the_steps_of_a_pattern) {
    Simulation sim;
    buzzer_play(&sim.buzzer, TWO, sim.now);
    CHECK(sim.run(12) == "###..####...");
}

TEST(buzzer_plays_all_steps_of_a_full_pattern) {
    Simulation sim;
    const uint16_t full[BUZZER_PATTERN_SIZE] = { 1, 1, 1, 1, 1, 1, 1, 3 };
    buzzer_play(&sim.buzzer, full, sim.now);
    CHECK(sim.run(12) == "#.#.#.#.....");
}

TEST(buzzer_is_playing_until_the_end_of_the_pattern) {
    Simulation sim;
    CHECK(!buzzer_is_playing(&sim.buzzer));
    buzzer_play(&sim.buzzer, TWO, sim.now);
    CHECK(buzzer_is_playing(&sim.buzzer));
    sim.run(9);
    CHECK(buzzer_is_playing(&sim.buzzer));
    sim.run(1);
    CHECK(!buzzer_is_playing(&sim.buzzer));
}

TEST(buzzer_new_pattern_stops_the_one_that_plays) {
    Simulation sim;
    const uint16_t longBeep[BUZZER_PATTERN_SIZE] = { 100 };
    buzzer_play(&sim.buzzer, longBeep, sim.now);
    CHECK(sim.run(10) == repeat('#', 10));
    buzzer_play(&sim.buzzer, TWO, sim.now);
    CHECK(sim.run(12) == "###..####...");
}

TEST(buzzer_keeps_the_timing_when_the_ticks_are_late) {
    Simulation sim;
    buzzer_play(&sim.buzzer, TWO, sim.now);
    // no tick for 4 ms (e.g. a HAL_Delay of SYSMCU): the second on step started at 5
    sim.now += 6;
    CHECK(sim.run(6) == "###...");
}

TEST(buzzer_ends_a_pattern_missed_by_late_ticks) {
    Simulation sim;
    buzzer_play(&sim.buzzer, TWO, sim.now);
    sim.now += 300;
    CHECK(sim.run(10) == repeat('.', 10));
}

TEST(buzzer_first_frame_only_gives_the_seq) {
    Simulation sim;
    // a pattern sent before SYSMCU started (e.g. before its firmware update)
    buzzer_request(&sim.buzzer, 7, BEEP, sim.now);
    CHECK(sim.run(10) == repeat('.', 10));
    buzzer_request(&sim.buzzer, 7, BEEP, sim.now);
    CHECK(sim.run(10) == repeat('.', 10));
    buzzer_request(&sim.buzzer, 8, BEEP, sim.now);
    CHECK(sim.run(10) == "#####.....");
}

TEST(buzzer_plays_once_per_seq) {
    Simulation sim;
    buzzer_request(&sim.buzzer, 0, NONE, sim.now);
    buzzer_request(&sim.buzzer, 1, BEEP, sim.now);
    CHECK(sim.run(3) == "###");
    // the same frame again while it plays and after it
    buzzer_request(&sim.buzzer, 1, BEEP, sim.now);
    CHECK(sim.run(7) == "##.....");
    buzzer_request(&sim.buzzer, 1, BEEP, sim.now);
    CHECK(sim.run(10) == repeat('.', 10));
}

TEST(buzzer_new_seq_with_the_same_pattern_plays_again) {
    Simulation sim;
    buzzer_request(&sim.buzzer, 0, NONE, sim.now);
    buzzer_request(&sim.buzzer, 1, BEEP, sim.now);
    CHECK(sim.run(10) == "#####.....");
    buzzer_request(&sim.buzzer, 2, BEEP, sim.now);
    CHECK(sim.run(10) == "#####.....");
}

TEST(buzzer_seq_wraps) {
    Simulation sim;
    buzzer_request(&sim.buzzer, 0xFFFFFFFF, NONE, sim.now);
    buzzer_request(&sim.buzzer, 0, BEEP, sim.now);
    CHECK(sim.run(10) == "#####.....");
}

TEST(buzzer_empty_pattern_stops_the_buzzer) {
    Simulation sim;
    buzzer_request(&sim.buzzer, 0, NONE, sim.now);
    const uint16_t longBeep[BUZZER_PATTERN_SIZE] = { 100 };
    buzzer_request(&sim.buzzer, 1, longBeep, sim.now);
    CHECK(sim.run(5) == "#####");
    buzzer_request(&sim.buzzer, 2, NONE, sim.now);
    CHECK(sim.run(5) == ".....");
}

TEST(buzzer_pattern_plays_to_its_end_without_frames) {
    Simulation sim;
    buzzer_request(&sim.buzzer, 0, NONE, sim.now);
    const uint16_t powerDown[BUZZER_PATTERN_SIZE] = { 100, 75, 100, 75, 200 };
    buzzer_request(&sim.buzzer, 1, powerDown, sim.now);
    CHECK(sim.run(560) == repeat('#', 100) + repeat('.', 75) + repeat('#', 100) + repeat('.', 75) + repeat('#', 200) + repeat('.', 10));
}
