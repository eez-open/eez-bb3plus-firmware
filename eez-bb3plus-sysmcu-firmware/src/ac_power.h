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
 * The AC power of the modules: the mains to the power supplies of the modules
 * through the two AC power relays of the mainboard, PWR_SSTART (through the
 * soft start resistor) and PWR_DIRECT ("BB3plus mainboard.pdf"; BB3:
 * psu::board::powerUp and powerDown).
 *
 *   on:  PWR_SSTART on, 700 ms, PWR_DIRECT on, 100 ms, PWR_SSTART off
 *   off: PWR_SSTART on, 50 ms, PWR_DIRECT off, 50 ms, PWR_SSTART off
 *
 * A sequence runs to its end, a request for the other state starts its
 * sequence after that.
 *
 * Portable C without dependencies: SYSMCU drives the relays with it, the BB3+
 * simulator simulates the board with it and the BB3+ unit tests test it.
 */

#ifndef AC_POWER_H
#define AC_POWER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The relays, as bits of the output register of the relay driver (the same as in coupling_relays.h). */
#define AC_POWER_SSTART (1u << 2) /* PWR_SSTART */
#define AC_POWER_DIRECT (1u << 3) /* PWR_DIRECT */

#define AC_POWER_ON_SSTART_MS  700u /* on: PWR_SSTART alone */
#define AC_POWER_ON_DIRECT_MS  100u /* on: PWR_SSTART and PWR_DIRECT */
#define AC_POWER_OFF_SSTART_MS 50u  /* off: PWR_SSTART and PWR_DIRECT */
#define AC_POWER_OFF_DIRECT_MS 50u  /* off: PWR_SSTART alone */

typedef enum {
    AC_POWER_OFF,
    AC_POWER_SWITCHING_ON_SSTART, /* output PWR_SSTART */
    AC_POWER_SWITCHING_ON_DIRECT, /* output PWR_SSTART and PWR_DIRECT */
    AC_POWER_ON,                  /* output PWR_DIRECT */
    AC_POWER_SWITCHING_OFF_SSTART, /* output PWR_SSTART and PWR_DIRECT */
    AC_POWER_SWITCHING_OFF_DIRECT, /* output PWR_SSTART */
} ac_power_phase_t;

typedef struct {
    bool request;    /* the requested state, on or off */
    uint8_t output;  /* the relays energized now (AC_POWER_SSTART, AC_POWER_DIRECT) */
    ac_power_phase_t phase;
    uint32_t phase_start_ms;
} ac_power_t;

/* Off, and off is requested. */
void ac_power_init(ac_power_t *ac_power);

/* Requests on or off, switched by ac_power_tick. */
void ac_power_request(ac_power_t *ac_power, bool on);

/*
 * Advances the switching; call it often (every ms or so). Returns true if
 * the output changed, then write ac_power->output to the relay driver.
 */
bool ac_power_tick(ac_power_t *ac_power, uint32_t now_ms);

/*
 * The relay driver hasn't switched the relays to ac_power->output yet (a
 * failed write it retries): call this instead of ac_power_tick until it has.
 * The time of a step counts from the last call.
 */
void ac_power_hold(ac_power_t *ac_power, uint32_t now_ms);

/* Switched on, the sequence is done. */
bool ac_power_is_on(const ac_power_t *ac_power);

/* True while switching on or off. */
bool ac_power_busy(const ac_power_t *ac_power);

#ifdef __cplusplus
}
#endif

#endif /* AC_POWER_H */
