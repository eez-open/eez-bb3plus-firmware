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

#include "buzzer.h"

void buzzer_init(buzzer_t *buzzer) {
	buzzer->step = BUZZER_PATTERN_SIZE;
	buzzer->step_start = 0;
	buzzer->seq = 0;
	buzzer->seq_known = false;
}

void buzzer_request(buzzer_t *buzzer, uint32_t seq, const uint16_t pattern[BUZZER_PATTERN_SIZE], uint32_t now) {
	if (buzzer->seq_known && seq != buzzer->seq) {
		buzzer_play(buzzer, pattern, now);
	}
	buzzer->seq = seq;
	buzzer->seq_known = true;
}

void buzzer_play(buzzer_t *buzzer, const uint16_t pattern[BUZZER_PATTERN_SIZE], uint32_t now) {
	for (int i = 0; i < BUZZER_PATTERN_SIZE; i++) {
		buzzer->pattern[i] = pattern[i];
	}
	buzzer->step = 0;
	buzzer->step_start = now;
}

bool buzzer_tick(buzzer_t *buzzer, uint32_t now) {
	while (buzzer->step < BUZZER_PATTERN_SIZE) {
		uint16_t duration = buzzer->pattern[buzzer->step];
		if (duration == 0) {
			buzzer->step = BUZZER_PATTERN_SIZE;
			break;
		}
		if (now - buzzer->step_start < duration) {
			// the even steps sound
			return buzzer->step % 2 == 0;
		}
		buzzer->step_start += duration;
		buzzer->step++;
	}
	return false;
}

bool buzzer_is_playing(const buzzer_t *buzzer) {
	return buzzer->step < BUZZER_PATTERN_SIZE;
}
