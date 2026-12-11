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
 * Coupling relays of the BB3+ mainboard, see coupling_relays.h.
 */

#include "coupling_relays.h"

#include <stddef.h>

/*
 * The forbidden pairs, from the relay contacts (coupling_contacts below):
 * - SER + PAR: CH1 In+ -> (K5) CH2 In- -> (K4) CH1 Out-
 * - SER + CGND: the series midpoint CH2 Out- = CH2 In- = CH1 In+ -> (K6) CH1 Out-
 * - CGND + SRA: CH2 Out+ -> (K7) CH1 Out- <- (K6) CH2 Out-
 * - SER + PAR3: CH3 across the series stack on the CH1 terminals
 * - PAR + PAR3: three modules in parallel, 15 A on the CH1 terminals
 */
static const struct {
    uint8_t relays;
    coupling_relays_check_t check;
} forbidden[] = {
    { COUPLING_RELAY_SER | COUPLING_RELAY_PAR, COUPLING_RELAYS_SER_PAR },
    { COUPLING_RELAY_SER | COUPLING_RELAY_CGND, COUPLING_RELAYS_SER_CGND },
    { COUPLING_RELAY_CGND | COUPLING_RELAY_SRA, COUPLING_RELAYS_CGND_SRA },
    { COUPLING_RELAY_SER | COUPLING_RELAY_PAR3, COUPLING_RELAYS_SER_PAR3 },
    { COUPLING_RELAY_PAR | COUPLING_RELAY_PAR3, COUPLING_RELAYS_PAR_PAR3 },
};

coupling_relays_check_t coupling_relays_check(uint8_t relays, uint8_t board) {
    if (relays & ~COUPLING_RELAYS_ALL) {
        return COUPLING_RELAYS_UNKNOWN_RELAY;
    }
    for (size_t i = 0; i < sizeof(forbidden) / sizeof(forbidden[0]); i++) {
        if ((relays & forbidden[i].relays) == forbidden[i].relays) {
            return forbidden[i].check;
        }
    }
    if ((relays & COUPLING_RELAY_PAR3) && (board & COUPLING_BOARD_K3C_SWAPPED)) {
        return COUPLING_RELAYS_PAR3_K3C;
    }
    return COUPLING_RELAYS_OK;
}

const char *coupling_relays_check_text(coupling_relays_check_t check) {
    switch (check) {
    case COUPLING_RELAYS_OK:
        return "OK";
    case COUPLING_RELAYS_UNKNOWN_RELAY:
        return "not a coupling relay";
    case COUPLING_RELAYS_SER_PAR:
        return "SER + PAR: CH1 shorted";
    case COUPLING_RELAYS_SER_CGND:
        return "SER + CGND: CH1 shorted";
    case COUPLING_RELAYS_CGND_SRA:
        return "CGND + SRA: CH2 shorted";
    case COUPLING_RELAYS_SER_PAR3:
        return "SER + PAR3: CH3 across the series output";
    case COUPLING_RELAYS_PAR_PAR3:
        return "PAR + PAR3: three modules in parallel";
    case COUPLING_RELAYS_PAR3_K3C:
        return "PAR3: K3C wiring of this board is swapped";
    }
    return "?";
}

void coupling_relays_init(coupling_relays_t *relays, uint8_t board) {
    relays->board = board;
    relays->target = 0;
    relays->output = 0;
    relays->phase = COUPLING_RELAYS_IDLE;
    relays->phase_start_ms = 0;
}

coupling_relays_check_t coupling_relays_request(coupling_relays_t *relays, uint8_t combination, uint32_t now_ms) {
    coupling_relays_check_t check = coupling_relays_check(combination, relays->board);
    if (check != COUPLING_RELAYS_OK) {
        return check;
    }

    if (combination == relays->target) {
        /* switched already, or on the way there */
        return COUPLING_RELAYS_OK;
    }

    relays->target = combination;
    if (relays->output != 0) {
        relays->phase = COUPLING_RELAYS_RELEASING;
        relays->phase_start_ms = now_ms;
        /* the output goes to 0 at the next tick */
    } else if (relays->phase == COUPLING_RELAYS_RELEASING) {
        /* keep waiting for the dead time that started when the relays were
           released */
    } else {
        relays->phase = COUPLING_RELAYS_RELEASING;
        /* from "all off": no dead time */
        relays->phase_start_ms = now_ms - COUPLING_RELAYS_DEAD_TIME_MS;
    }
    return COUPLING_RELAYS_OK;
}

void coupling_relays_hold(coupling_relays_t *relays, uint32_t now_ms) {
    if (relays->phase != COUPLING_RELAYS_IDLE) {
        relays->phase_start_ms = now_ms;
    }
}

bool coupling_relays_tick(coupling_relays_t *relays, uint32_t now_ms) {
    switch (relays->phase) {
    case COUPLING_RELAYS_IDLE:
        return false;

    case COUPLING_RELAYS_RELEASING:
        if (relays->output != 0) {
            relays->output = 0;
            relays->phase_start_ms = now_ms;
            return true;
        }
        if ((uint32_t)(now_ms - relays->phase_start_ms) < COUPLING_RELAYS_DEAD_TIME_MS) {
            return false;
        }
        if (relays->target == 0) {
            relays->phase = COUPLING_RELAYS_IDLE;
            return false;
        }
        relays->output = relays->target;
        relays->phase = COUPLING_RELAYS_SETTLING;
        relays->phase_start_ms = now_ms;
        return true;

    case COUPLING_RELAYS_SETTLING:
        if ((uint32_t)(now_ms - relays->phase_start_ms) >= COUPLING_RELAYS_SETTLE_MS) {
            relays->phase = COUPLING_RELAYS_IDLE;
        }
        return false;
    }
    return false;
}

bool coupling_relays_busy(const coupling_relays_t *relays) {
    return relays->phase != COUPLING_RELAYS_IDLE;
}

/* The nets at the relay pins (mainboard PCB, the same r1B1 to r1B4 but K3C). */
#define CONTACTS(K3C_COMMON, K3C_NC)                                                                                \
    {                                                                                                               \
        { COUPLING_RELAY_SER, COUPLING_NET_CH1_IN_POS, COUPLING_NET_CH1_OUT_POS, COUPLING_NET_CH2_IN_NEG },         \
        { COUPLING_RELAY_SER, COUPLING_NET_CH2_IN_POS, COUPLING_NET_SRA_SER, COUPLING_NET_CH1_OUT_POS },            \
        { COUPLING_RELAY_PAR, COUPLING_NET_SRA_SER, COUPLING_NET_CH2_OUT_POS, COUPLING_NET_CH1_OUT_POS },           \
        { COUPLING_RELAY_PAR, COUPLING_NET_CH2_IN_NEG, COUPLING_NET_CH2_OUT_NEG, COUPLING_NET_CH1_OUT_NEG },        \
        { COUPLING_RELAY_CGND, COUPLING_NET_CH2_OUT_NEG, COUPLING_NET_NONE, COUPLING_NET_CH1_OUT_NEG },             \
        { COUPLING_RELAY_CGND, COUPLING_NET_CH2_OUT_NEG, COUPLING_NET_NONE, COUPLING_NET_CH3_IN_NEG },              \
        { COUPLING_RELAY_SRA, COUPLING_NET_CH2_OUT_POS, COUPLING_NET_NONE, COUPLING_NET_CH1_OUT_NEG },              \
        { COUPLING_RELAY_SRA, COUPLING_NET_CH2_OUT_POS, COUPLING_NET_NONE, COUPLING_NET_CH1_OUT_NEG },              \
        { COUPLING_RELAY_PAR3, COUPLING_NET_CH3_IN_NEG, COUPLING_NET_CH3_OUT_NEG, COUPLING_NET_CH1_OUT_NEG },       \
        { COUPLING_RELAY_PAR3, K3C_COMMON, K3C_NC, COUPLING_NET_CH1_OUT_POS },                                      \
    }

static const coupling_contact_t contacts[] = CONTACTS(COUPLING_NET_CH3_IN_POS, COUPLING_NET_CH3_OUT_POS);

/* r1B1 to r1B3: K3C has the terminal on the common pin and the power stage on the
   normally closed one */
static const coupling_contact_t contacts_k3c_swapped[] = CONTACTS(COUPLING_NET_CH3_OUT_POS, COUPLING_NET_CH3_IN_POS);

int coupling_relays_contacts(uint8_t board, const coupling_contact_t **result) {
    *result = (board & COUPLING_BOARD_K3C_SWAPPED) ? contacts_k3c_swapped : contacts;
    return (int)(sizeof(contacts) / sizeof(contacts[0]));
}
