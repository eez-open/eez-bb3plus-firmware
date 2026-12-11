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
 * Unit tests of the coupling relay rules (eez-bb3plus-sysmcu-firmware/Core/Src/coupling_relays.c,
 * the code of the SYSMCU firmware that BB3+ also compiles).
 *
 * The allowed combinations are checked against the relay contacts: every
 * module is a 1 V source between its In+ and In-, the closed contacts connect
 * nets, and a combination is dangerous if the voltages can't be solved (a
 * source shorted, or a source across two in series) or if more than two power
 * stages are in parallel on the CH1 terminals (15 A).
 */

#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "test.h"

#include "../../eez-bb3plus-sysmcu-firmware/Core/Inc/coupling_relays.h"

static const uint8_t RELAYS[] = {
    COUPLING_RELAY_SRA, COUPLING_RELAY_CGND, COUPLING_RELAY_SER, COUPLING_RELAY_PAR, COUPLING_RELAY_PAR3,
};
#define NUM_RELAYS (sizeof(RELAYS) / sizeof(RELAYS[0]))

/* combination number 0..31 -> relay bits */
static uint8_t combination(unsigned n) {
    uint8_t relays = 0;
    for (unsigned i = 0; i < NUM_RELAYS; i++) {
        if (n & (1u << i)) {
            relays |= RELAYS[i];
        }
    }
    return relays;
}

static void relays_text(uint8_t relays, char *text, size_t size) {
    static const char *names[] = { "SRA", "CGND", "SER", "PAR", "PAR3" };
    text[0] = 0;
    for (unsigned i = 0; i < NUM_RELAYS; i++) {
        if (relays & RELAYS[i]) {
            if (text[0]) {
                strncat(text, "+", size - strlen(text) - 1);
            }
            strncat(text, names[i], size - strlen(text) - 1);
        }
    }
    if (!text[0]) {
        snprintf(text, size, "NONE");
    }
}

/*
 * Union-find over the nets where each net has an offset to its root: the
 * potential difference. "wires" joins the nets connected by closed contacts,
 * "potentials" also the sources, every module a 1 V source "In+ = In- + 1".
 * A conflict in "potentials" is a source that is shorted or across two in
 * series.
 */
typedef struct {
    int parent[COUPLING_NET_COUNT];
    int offset[COUPLING_NET_COUNT]; /* potential - potential of parent */
    bool conflict;
} union_find_t;

typedef struct {
    union_find_t wires;
    union_find_t potentials;
    bool conflict;
} nets_t;

static int find(union_find_t *uf, int net, int *potential) {
    int p = 0;
    while (uf->parent[net] != net) {
        p += uf->offset[net];
        net = uf->parent[net];
    }
    *potential = p;
    return net;
}

/* potential(b) = potential(a) + difference */
static void join(union_find_t *uf, int a, int b, int difference) {
    int pa, pb;
    int ra = find(uf, a, &pa);
    int rb = find(uf, b, &pb);
    if (ra == rb) {
        if (pb - pa != difference) {
            uf->conflict = true;
        }
        return;
    }
    uf->parent[rb] = ra;
    uf->offset[rb] = pa + difference - pb;
}

static void init(union_find_t *uf) {
    for (int i = 0; i < COUPLING_NET_COUNT; i++) {
        uf->parent[i] = i;
        uf->offset[i] = 0;
    }
    uf->conflict = false;
}

/* connected by closed contacts */
static bool connected(nets_t *nets, int a, int b) {
    int pa, pb;
    return find(&nets->wires, a, &pa) == find(&nets->wires, b, &pb);
}

/* potential(b) - potential(a), false if they are not related */
static bool voltage(nets_t *nets, int a, int b, int *difference) {
    int pa, pb;
    if (find(&nets->potentials, a, &pa) != find(&nets->potentials, b, &pb)) {
        return false;
    }
    *difference = pb - pa;
    return true;
}

static void solve(uint8_t relays, uint8_t board, nets_t *nets) {
    init(&nets->wires);
    init(&nets->potentials);

    const coupling_contact_t *contacts;
    int count = coupling_relays_contacts(board, &contacts);
    for (int i = 0; i < count; i++) {
        int other = (relays & contacts[i].relay) ? contacts[i].normally_open : contacts[i].normally_closed;
        if (other != COUPLING_NET_NONE) {
            join(&nets->wires, contacts[i].common, other, 0);
            join(&nets->potentials, contacts[i].common, other, 0);
        }
    }

    join(&nets->potentials, COUPLING_NET_CH1_OUT_NEG, COUPLING_NET_CH1_IN_POS, 1);
    join(&nets->potentials, COUPLING_NET_CH2_IN_NEG, COUPLING_NET_CH2_IN_POS, 1);
    join(&nets->potentials, COUPLING_NET_CH3_IN_NEG, COUPLING_NET_CH3_IN_POS, 1);
    nets->conflict = nets->potentials.conflict;
}

/* power stages whose In+ and In- are on the CH1 terminals */
static int parallel_on_ch1(nets_t *nets) {
    static const int stages[3][2] = {
        { COUPLING_NET_CH1_IN_POS, COUPLING_NET_CH1_OUT_NEG },
        { COUPLING_NET_CH2_IN_POS, COUPLING_NET_CH2_IN_NEG },
        { COUPLING_NET_CH3_IN_POS, COUPLING_NET_CH3_IN_NEG },
    };
    int count = 0;
    for (int i = 0; i < 3; i++) {
        if (connected(nets, stages[i][0], COUPLING_NET_CH1_OUT_POS) && connected(nets, stages[i][1], COUPLING_NET_CH1_OUT_NEG)) {
            count++;
        }
    }
    return count;
}

TEST(nothing_energized_every_module_on_its_own_terminals) {
    nets_t nets;
    solve(0, 0, &nets);
    CHECK(!nets.conflict);
    CHECK(connected(&nets, COUPLING_NET_CH1_IN_POS, COUPLING_NET_CH1_OUT_POS));
    CHECK(connected(&nets, COUPLING_NET_CH2_IN_POS, COUPLING_NET_CH2_OUT_POS));
    CHECK(connected(&nets, COUPLING_NET_CH2_IN_NEG, COUPLING_NET_CH2_OUT_NEG));
    CHECK(connected(&nets, COUPLING_NET_CH3_IN_POS, COUPLING_NET_CH3_OUT_POS));
    CHECK(connected(&nets, COUPLING_NET_CH3_IN_NEG, COUPLING_NET_CH3_OUT_NEG));
    CHECK(!connected(&nets, COUPLING_NET_CH1_OUT_NEG, COUPLING_NET_CH2_OUT_NEG));
}

TEST(series_stack_on_ch1_terminals) {
    nets_t nets;
    solve(COUPLING_MODE_SER, 0, &nets);
    CHECK(!nets.conflict);
    int u = 0;
    CHECK(voltage(&nets, COUPLING_NET_CH1_OUT_NEG, COUPLING_NET_CH1_OUT_POS, &u));
    CHECK_EQ(u, 2);
    /* the CH2 negative terminal at the midpoint, the positive one open */
    CHECK(connected(&nets, COUPLING_NET_CH2_OUT_NEG, COUPLING_NET_CH1_IN_POS));
    CHECK(!connected(&nets, COUPLING_NET_CH2_OUT_POS, COUPLING_NET_CH2_IN_POS));
    CHECK(!connected(&nets, COUPLING_NET_CH2_OUT_POS, COUPLING_NET_CH1_OUT_POS));
}

TEST(parallel_two_stages_on_ch1_terminals) {
    nets_t nets;
    solve(COUPLING_MODE_PAR1_2, 0, &nets);
    CHECK(!nets.conflict);
    CHECK_EQ(parallel_on_ch1(&nets), 2);
    /* the CH2 terminals are disconnected */
    CHECK(!connected(&nets, COUPLING_NET_CH2_OUT_POS, COUPLING_NET_CH2_IN_POS));
    CHECK(!connected(&nets, COUPLING_NET_CH2_OUT_NEG, COUPLING_NET_CH2_IN_NEG));
}

TEST(par3_puts_ch3_in_parallel_with_ch1) {
    nets_t nets;
    solve(COUPLING_MODE_PAR1_3, 0, &nets);
    CHECK(!nets.conflict);
    CHECK_EQ(parallel_on_ch1(&nets), 2);
    CHECK(connected(&nets, COUPLING_NET_CH3_IN_POS, COUPLING_NET_CH1_OUT_POS));
}

TEST(par3_with_swapped_k3c_leaves_the_ch3_stage_open) {
    nets_t nets;
    solve(COUPLING_MODE_PAR1_3, COUPLING_BOARD_K3C_SWAPPED, &nets);
    CHECK_EQ(parallel_on_ch1(&nets), 1);
    CHECK(!connected(&nets, COUPLING_NET_CH3_IN_POS, COUPLING_NET_CH1_OUT_POS));
    CHECK(connected(&nets, COUPLING_NET_CH3_OUT_POS, COUPLING_NET_CH1_OUT_POS));
}

TEST(common_ground_joins_the_negatives) {
    nets_t nets;
    solve(COUPLING_MODE_CGND, 0, &nets);
    CHECK(!nets.conflict);
    CHECK(connected(&nets, COUPLING_NET_CH1_OUT_NEG, COUPLING_NET_CH2_OUT_NEG));
    CHECK(connected(&nets, COUPLING_NET_CH1_OUT_NEG, COUPLING_NET_CH3_OUT_NEG));
    CHECK(!connected(&nets, COUPLING_NET_CH1_OUT_POS, COUPLING_NET_CH2_OUT_POS));
}

TEST(split_rails_join_ch1_negative_and_ch2_positive) {
    nets_t nets;
    solve(COUPLING_MODE_SRA, 0, &nets);
    CHECK(!nets.conflict);
    CHECK(connected(&nets, COUPLING_NET_CH1_OUT_NEG, COUPLING_NET_CH2_OUT_POS));
    int u = 0;
    CHECK(voltage(&nets, COUPLING_NET_CH2_OUT_NEG, COUPLING_NET_CH1_OUT_POS, &u));
    CHECK_EQ(u, 2);
}

/* every combination, both board variants: the check agrees with the circuit */
TEST(check_agrees_with_the_contacts_for_all_combinations) {
    for (unsigned board = 0; board <= COUPLING_BOARD_K3C_SWAPPED; board++) {
        for (unsigned n = 0; n < (1u << NUM_RELAYS); n++) {
            uint8_t relays = combination(n);
            nets_t nets;
            solve(relays, (uint8_t)board, &nets);
            bool dangerous = nets.conflict || parallel_on_ch1(&nets) > 2;
            bool refused_by_board = (relays & COUPLING_RELAY_PAR3) && (board & COUPLING_BOARD_K3C_SWAPPED);
            /* refused also where the circuit is safe: PAR + PAR3 also when
               the swapped K3C makes it two stages only; CGND + SRA also with
               PAR, where it shorts only the CH2 terminals (PAR disconnects
               them from the CH2 power stage) */
            bool par_par3 = (relays & COUPLING_RELAY_PAR) && (relays & COUPLING_RELAY_PAR3);
            bool cgnd_sra = (relays & COUPLING_RELAY_CGND) && (relays & COUPLING_RELAY_SRA);
            bool expected_ok = !dangerous && !refused_by_board && !par_par3 && !cgnd_sra;
            coupling_relays_check_t check = coupling_relays_check(relays, (uint8_t)board);
            if ((check == COUPLING_RELAYS_OK) != expected_ok) {
                char text[64];
                relays_text(relays, text, sizeof(text));
                FAIL("board %u, %s: check says \"%s\", the circuit says %s", board, text,
                     coupling_relays_check_text(check), expected_ok ? "allowed" : "dangerous");
            }
        }
    }
}

TEST(the_modes_are_allowed) {
    CHECK_EQ(coupling_relays_check(COUPLING_MODE_NONE, 0), COUPLING_RELAYS_OK);
    CHECK_EQ(coupling_relays_check(COUPLING_MODE_SER, 0), COUPLING_RELAYS_OK);
    CHECK_EQ(coupling_relays_check(COUPLING_MODE_PAR1_2, 0), COUPLING_RELAYS_OK);
    CHECK_EQ(coupling_relays_check(COUPLING_MODE_PAR1_3, 0), COUPLING_RELAYS_OK);
    CHECK_EQ(coupling_relays_check(COUPLING_MODE_CGND, 0), COUPLING_RELAYS_OK);
    CHECK_EQ(coupling_relays_check(COUPLING_MODE_SRA, 0), COUPLING_RELAYS_OK);
    CHECK_EQ(coupling_relays_check(COUPLING_MODE_PAR1_2 | COUPLING_MODE_CGND, 0), COUPLING_RELAYS_OK);
    CHECK_EQ(coupling_relays_check(COUPLING_MODE_PAR1_3, COUPLING_BOARD_K3C_SWAPPED), COUPLING_RELAYS_PAR3_K3C);
    CHECK_EQ(coupling_relays_check(1u << 2, 0), COUPLING_RELAYS_UNKNOWN_RELAY);
    CHECK_EQ(coupling_relays_check(1u << 7, 0), COUPLING_RELAYS_UNKNOWN_RELAY);
}

/*
 * Switching from every allowed combination to every other: the output is
 * always an allowed combination, two different combinations are separated by
 * "all off" for at least the dead time, and the target is reached.
 */
static void run_switch(uint8_t from, uint8_t to) {
    coupling_relays_t relays;
    coupling_relays_init(&relays, 0);
    uint32_t now = 1000;

    CHECK_EQ(coupling_relays_request(&relays, from, now), COUPLING_RELAYS_OK);
    while (coupling_relays_busy(&relays)) {
        coupling_relays_tick(&relays, ++now);
    }
    CHECK_EQ(relays.output, from);

    CHECK_EQ(coupling_relays_request(&relays, to, now), COUPLING_RELAYS_OK);
    uint8_t last = relays.output;
    uint32_t off_since = 0;
    uint32_t start = now;
    while (coupling_relays_busy(&relays) && now - start < 1000) {
        if (coupling_relays_tick(&relays, ++now)) {
            CHECK_EQ(coupling_relays_check(relays.output, 0), COUPLING_RELAYS_OK);
            if (relays.output == 0) {
                off_since = now;
            } else {
                CHECK_EQ(last, 0);
                if (from != 0) {
                    CHECK(now - off_since >= COUPLING_RELAYS_DEAD_TIME_MS);
                }
            }
            last = relays.output;
        }
    }
    CHECK(!coupling_relays_busy(&relays));
    CHECK_EQ(relays.output, to);
    CHECK(now - start <= COUPLING_RELAYS_DEAD_TIME_MS + COUPLING_RELAYS_SETTLE_MS + 2);
}

TEST(switching_between_all_allowed_combinations) {
    for (unsigned a = 0; a < (1u << NUM_RELAYS); a++) {
        for (unsigned b = 0; b < (1u << NUM_RELAYS); b++) {
            uint8_t from = combination(a);
            uint8_t to = combination(b);
            if (from != to && coupling_relays_check(from, 0) == COUPLING_RELAYS_OK &&
                coupling_relays_check(to, 0) == COUPLING_RELAYS_OK) {
                run_switch(from, to);
            }
        }
    }
}

TEST(a_forbidden_request_changes_nothing) {
    coupling_relays_t relays;
    coupling_relays_init(&relays, 0);
    coupling_relays_request(&relays, COUPLING_MODE_SER, 0);
    for (uint32_t t = 1; t < 100; t++) {
        coupling_relays_tick(&relays, t);
    }
    CHECK_EQ(coupling_relays_request(&relays, COUPLING_RELAY_SER | COUPLING_RELAY_PAR, 100), COUPLING_RELAYS_SER_PAR);
    CHECK(!coupling_relays_busy(&relays));
    CHECK(!coupling_relays_tick(&relays, 101));
    CHECK_EQ(relays.output, COUPLING_MODE_SER);
    CHECK_EQ(relays.target, COUPLING_MODE_SER);
}

TEST(a_new_request_while_switching_goes_through_all_off) {
    coupling_relays_t relays;
    coupling_relays_init(&relays, 0);
    uint32_t now = 0;
    coupling_relays_request(&relays, COUPLING_MODE_SER, now);
    coupling_relays_tick(&relays, ++now);
    CHECK_EQ(relays.output, COUPLING_MODE_SER);
    CHECK(coupling_relays_busy(&relays)); /* settling */

    CHECK_EQ(coupling_relays_request(&relays, COUPLING_MODE_PAR1_2, now), COUPLING_RELAYS_OK);
    coupling_relays_tick(&relays, ++now);
    CHECK_EQ(relays.output, 0);
    uint32_t off = now;
    while (relays.output == 0) {
        coupling_relays_tick(&relays, ++now);
    }
    CHECK_EQ(relays.output, COUPLING_MODE_PAR1_2);
    CHECK(now - off >= COUPLING_RELAYS_DEAD_TIME_MS);
}

TEST(the_same_request_again_does_not_restart) {
    coupling_relays_t relays;
    coupling_relays_init(&relays, 0);
    coupling_relays_request(&relays, COUPLING_MODE_CGND, 0);
    coupling_relays_tick(&relays, 1);
    CHECK_EQ(relays.output, COUPLING_MODE_CGND);
    coupling_relays_request(&relays, COUPLING_MODE_CGND, 2);
    CHECK(!coupling_relays_tick(&relays, 3));
    CHECK_EQ(relays.output, COUPLING_MODE_CGND);
}

TEST(the_dead_time_counts_from_the_end_of_a_hold) {
    coupling_relays_t relays;
    coupling_relays_init(&relays, 0);
    uint32_t now = 0;
    coupling_relays_request(&relays, COUPLING_MODE_SER, now);
    while (coupling_relays_busy(&relays)) {
        coupling_relays_tick(&relays, ++now);
    }

    /* the write of "all off" failed: the driver holds for 50 ms */
    coupling_relays_request(&relays, COUPLING_MODE_PAR1_2, now);
    CHECK(coupling_relays_tick(&relays, ++now));
    CHECK_EQ(relays.output, 0);
    for (int i = 0; i < 50; i++) {
        coupling_relays_hold(&relays, ++now);
    }
    uint32_t written = now;
    while (relays.output == 0) {
        coupling_relays_tick(&relays, ++now);
    }
    CHECK_EQ(relays.output, COUPLING_MODE_PAR1_2);
    CHECK(now - written >= COUPLING_RELAYS_DEAD_TIME_MS);

    /* the write of the new combination failed: settling counts from the hold end */
    coupling_relays_hold(&relays, now += 100);
    uint32_t held = now;
    CHECK(coupling_relays_busy(&relays));
    while (coupling_relays_busy(&relays)) {
        coupling_relays_tick(&relays, ++now);
    }
    CHECK(now - held >= COUPLING_RELAYS_SETTLE_MS);
}

TEST(back_to_none) {
    coupling_relays_t relays;
    coupling_relays_init(&relays, 0);
    coupling_relays_request(&relays, COUPLING_MODE_SRA, 0);
    for (uint32_t t = 1; t < 100; t++) {
        coupling_relays_tick(&relays, t);
    }
    coupling_relays_request(&relays, COUPLING_MODE_NONE, 100);
    CHECK(coupling_relays_tick(&relays, 101));
    CHECK_EQ(relays.output, 0);
    for (uint32_t t = 102; t < 200; t++) {
        CHECK(!coupling_relays_tick(&relays, t));
    }
    CHECK(!coupling_relays_busy(&relays));
}
