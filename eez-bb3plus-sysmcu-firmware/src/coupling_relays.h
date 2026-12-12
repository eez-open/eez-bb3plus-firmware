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
 * Coupling relays of the BB3+ mainboard (r1B1 to r1B4; r1B4 sheet "Trigger switch matrix,
 * Power modules coupling"): which relay combinations are allowed, and the
 * switching from one combination to another through "all off" with a dead
 * time.
 *
 * Portable C without dependencies: SYSMCU drives the relays with it, and BB3+
 * compiles this file and coupling_relays.c for the simulator and its own
 * checks.
 */

#ifndef COUPLING_RELAYS_H
#define COUPLING_RELAYS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The relays, as bits of the output register of the relay driver: the
 * TLE75008 on r1B1 to r1B3, the FXL6408 (IC27, through the ULN2003 IC28) on
 * r1B4. Bits 2 and 3 are the AC power relays PWR_SSTART and
 * PWR_DIRECT, bit 7 is CM5_CTRL on R1B2 (TLE75008) and not connected on r1B4.
 */
#define COUPLING_RELAY_SRA   (1u << 0) /* K7: CH2 Out+ to CH1 Out-, split rails */
#define COUPLING_RELAY_CGND  (1u << 1) /* K6: CH2 Out- to CH1 Out- and CH3 In-, common ground */
#define COUPLING_RELAY_SER   (1u << 4) /* K5: CH1 + CH2 in series on the CH1 terminals */
#define COUPLING_RELAY_PAR   (1u << 5) /* K4: CH1 + CH2 in parallel on the CH1 terminals */
#define COUPLING_RELAY_PAR3  (1u << 6) /* K3: CH3 in parallel with the CH1 terminals */

#define COUPLING_RELAYS_ALL \
    (COUPLING_RELAY_SRA | COUPLING_RELAY_CGND | COUPLING_RELAY_SER | COUPLING_RELAY_PAR | COUPLING_RELAY_PAR3)

/* The modes the CM5 asks for are relay combinations. */
#define COUPLING_MODE_NONE    0u
#define COUPLING_MODE_SER     COUPLING_RELAY_SER
#define COUPLING_MODE_PAR1_2  COUPLING_RELAY_PAR
#define COUPLING_MODE_PAR1_3  COUPLING_RELAY_PAR3
#define COUPLING_MODE_CGND    COUPLING_RELAY_CGND
#define COUPLING_MODE_SRA     COUPLING_RELAY_SRA

/* Board variants that change what is allowed. */
#define COUPLING_BOARD_K3C_SWAPPED (1u << 0) /* r1B1 to r1B3: K3C pins 21 and 22 swapped, PAR3 doesn't work */

typedef enum {
    COUPLING_RELAYS_OK = 0,
    COUPLING_RELAYS_UNKNOWN_RELAY,   /* a bit that is not a coupling relay */
    COUPLING_RELAYS_SER_PAR,         /* CH1 power stage shorted */
    COUPLING_RELAYS_SER_CGND,        /* CH1 shorted (the series midpoint to CH1 Out-) */
    COUPLING_RELAYS_CGND_SRA,        /* CH2 shorted */
    COUPLING_RELAYS_SER_PAR3,        /* CH3 across the 80 V series output */
    COUPLING_RELAYS_PAR_PAR3,        /* three in parallel, 15 A, too much for the connectors */
    COUPLING_RELAYS_PAR3_K3C,        /* PAR3 on a board with the swapped K3C */
} coupling_relays_check_t;

/* Checks a relay combination. board: COUPLING_BOARD_* flags. */
coupling_relays_check_t coupling_relays_check(uint8_t relays, uint8_t board);

/* Text of a check result, e.g. "SER + PAR: CH1 shorted". */
const char *coupling_relays_check_text(coupling_relays_check_t check);

/*
 * Switching. All relays are released, and after COUPLING_RELAYS_DEAD_TIME_MS
 * the new combination is energized; after COUPLING_RELAYS_SETTLE_MS the
 * contacts have settled and the switching is done. A change from "all off"
 * starts with the second step. So two combinations never overlap: the
 * changeover contacts of a released relay are back on their normally closed
 * side before another relay moves.
 *
 * RT424012: operate time 7 ms, release time 4 ms, bounce included.
 */
#define COUPLING_RELAYS_DEAD_TIME_MS 20u
#define COUPLING_RELAYS_SETTLE_MS    20u

typedef enum {
    COUPLING_RELAYS_IDLE,        /* output is the switched combination */
    COUPLING_RELAYS_RELEASING,   /* output is 0, waiting for the dead time */
    COUPLING_RELAYS_SETTLING,    /* output is target, waiting for the contacts */
} coupling_relays_phase_t;

typedef struct {
    uint8_t board;      /* COUPLING_BOARD_* */
    uint8_t target;     /* the requested combination */
    uint8_t output;     /* the relays energized now (the relay driver bits) */
    coupling_relays_phase_t phase;
    uint32_t phase_start_ms;
} coupling_relays_t;

void coupling_relays_init(coupling_relays_t *relays, uint8_t board);

/*
 * Requests a combination. A forbidden one is refused (the result says why)
 * and changes nothing. A new request while switching starts again from
 * "all off".
 */
coupling_relays_check_t coupling_relays_request(coupling_relays_t *relays, uint8_t combination, uint32_t now_ms);

/*
 * Advances the switching; call it often (every ms or so). Returns true if
 * the output changed, then write relays->output to the relay driver.
 */
bool coupling_relays_tick(coupling_relays_t *relays, uint32_t now_ms);

/*
 * The relay driver hasn't switched the relays to relays->output yet (a failed
 * write it retries): call this instead of coupling_relays_tick until it has.
 * The dead time and the settling count from the last call, so the relays
 * never go from one combination to another without "all off" in between.
 */
void coupling_relays_hold(coupling_relays_t *relays, uint32_t now_ms);

/* True while switching. */
bool coupling_relays_busy(const coupling_relays_t *relays);

/*
 * The contacts of the relays, for the simulator and the tests: the nets of
 * the mainboard PCB at the relay pins. CH1 In- is CH1 Out- (not switched).
 */
typedef enum {
    COUPLING_NET_NONE = -1,
    COUPLING_NET_CH1_IN_POS,
    COUPLING_NET_CH1_OUT_POS,
    COUPLING_NET_CH1_OUT_NEG,
    COUPLING_NET_CH2_IN_POS,
    COUPLING_NET_CH2_IN_NEG,
    COUPLING_NET_CH2_OUT_POS,
    COUPLING_NET_CH2_OUT_NEG,
    COUPLING_NET_CH3_IN_POS,
    COUPLING_NET_CH3_IN_NEG,
    COUPLING_NET_CH3_OUT_POS,
    COUPLING_NET_CH3_OUT_NEG,
    COUPLING_NET_SRA_SER,
    COUPLING_NET_COUNT
} coupling_net_t;

typedef struct {
    uint8_t relay;          /* COUPLING_RELAY_* */
    int8_t common;          /* pin 11 / 21 */
    int8_t normally_closed; /* pin 12 / 22, COUPLING_NET_NONE if not connected */
    int8_t normally_open;   /* pin 14 / 24 */
} coupling_contact_t;

/*
 * The contacts: 10, two per relay. board selects the K3C wiring. Returns the
 * number of contacts.
 */
int coupling_relays_contacts(uint8_t board, const coupling_contact_t **contacts);

#ifdef __cplusplus
}
#endif

#endif /* COUPLING_RELAYS_H */
