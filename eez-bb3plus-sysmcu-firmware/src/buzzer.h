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
 * The buzzer of the mainboard (SP1, CMI-9605-1280T on SPKR_OUT through Q2,
 * "BB3plus mainboard.pdf"): an indicator with its own oscillator, it sounds
 * one tone (2.7 kHz) while SPKR_OUT is high. It can only be switched on and
 * off, so a sound of BB3+ is a pattern: durations in ms, alternately on and
 * off, starting with on.
 *
 * BB3+ sends the pattern in every data frame (SYSMCU_Data buzzer_seq and
 * buzzer_pattern) and changes buzzer_seq for each new sound: the pattern
 * plays when buzzer_seq differs from the one of the previous data frame. A
 * new pattern stops the one that plays. A pattern plays to its end also when
 * the frames stop.
 *
 * SYSMCU itself plays only the boot sound and the beep when the power is cut
 * after the CM5 has shut down, with buzzer_play (main.c).
 *
 * Portable C without dependencies: SYSMCU drives SPKR_OUT with it, the BB3+
 * simulator simulates the buzzer with it and the BB3+ unit tests test it.
 */

#ifndef BUZZER_H
#define BUZZER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// the durations of a pattern, a 0 ends a shorter one
#define BUZZER_PATTERN_SIZE 8

typedef struct {
	uint16_t pattern[BUZZER_PATTERN_SIZE];
	// the step of the pattern that plays, BUZZER_PATTERN_SIZE when none
	uint8_t step;
	// the start of the step (ms)
	uint32_t step_start;
	// buzzer_seq of the previous data frame
	uint32_t seq;
	// a data frame came: seq is known
	bool seq_known;
} buzzer_t;

// silent, waits for the first data frame
void buzzer_init(buzzer_t *buzzer);

// A data frame: plays the pattern when seq differs from the one of the
// previous data frame. The first data frame after the start only gives seq:
// BB3+ sent its pattern before (e.g. before a firmware update of SYSMCU).
void buzzer_request(buzzer_t *buzzer, uint32_t seq, const uint16_t pattern[BUZZER_PATTERN_SIZE], uint32_t now);

// Plays the pattern from its start, stops the one that plays.
void buzzer_play(buzzer_t *buzzer, const uint16_t pattern[BUZZER_PATTERN_SIZE], uint32_t now);

// Moves through the pattern; returns the state of the buzzer: true while it
// sounds.
bool buzzer_tick(buzzer_t *buzzer, uint32_t now);

// A pattern plays: until the buzzer_tick that reaches its end.
bool buzzer_is_playing(const buzzer_t *buzzer);

#ifdef __cplusplus
}
#endif

#endif /* BUZZER_H */
