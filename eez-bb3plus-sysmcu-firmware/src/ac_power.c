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
 * The AC power of the modules, see ac_power.h.
 */

#include "ac_power.h"

void ac_power_init(ac_power_t *ac_power) {
    ac_power->request = false;
    ac_power->output = 0;
    ac_power->phase = AC_POWER_OFF;
    ac_power->phase_start_ms = 0;
}

void ac_power_request(ac_power_t *ac_power, bool on) {
    ac_power->request = on;
}

static bool next_phase(ac_power_t *ac_power, ac_power_phase_t phase, uint8_t output, uint32_t now_ms) {
    ac_power->phase = phase;
    ac_power->phase_start_ms = now_ms;
    if (output == ac_power->output) {
        return false;
    }
    ac_power->output = output;
    return true;
}

static bool elapsed(const ac_power_t *ac_power, uint32_t duration_ms, uint32_t now_ms) {
    return now_ms - ac_power->phase_start_ms >= duration_ms;
}

bool ac_power_tick(ac_power_t *ac_power, uint32_t now_ms) {
    switch (ac_power->phase) {
    case AC_POWER_OFF:
        if (ac_power->request) {
            return next_phase(ac_power, AC_POWER_SWITCHING_ON_SSTART, AC_POWER_SSTART, now_ms);
        }
        return false;

    case AC_POWER_SWITCHING_ON_SSTART:
        if (elapsed(ac_power, AC_POWER_ON_SSTART_MS, now_ms)) {
            return next_phase(ac_power, AC_POWER_SWITCHING_ON_DIRECT, AC_POWER_SSTART | AC_POWER_DIRECT, now_ms);
        }
        return false;

    case AC_POWER_SWITCHING_ON_DIRECT:
        if (elapsed(ac_power, AC_POWER_ON_DIRECT_MS, now_ms)) {
            return next_phase(ac_power, AC_POWER_ON, AC_POWER_DIRECT, now_ms);
        }
        return false;

    case AC_POWER_ON:
        if (!ac_power->request) {
            return next_phase(ac_power, AC_POWER_SWITCHING_OFF_SSTART, AC_POWER_SSTART | AC_POWER_DIRECT, now_ms);
        }
        return false;

    case AC_POWER_SWITCHING_OFF_SSTART:
        if (elapsed(ac_power, AC_POWER_OFF_SSTART_MS, now_ms)) {
            return next_phase(ac_power, AC_POWER_SWITCHING_OFF_DIRECT, AC_POWER_SSTART, now_ms);
        }
        return false;

    case AC_POWER_SWITCHING_OFF_DIRECT:
        if (elapsed(ac_power, AC_POWER_OFF_DIRECT_MS, now_ms)) {
            return next_phase(ac_power, AC_POWER_OFF, 0, now_ms);
        }
        return false;
    }

    return false;
}

void ac_power_hold(ac_power_t *ac_power, uint32_t now_ms) {
    if (ac_power->phase != AC_POWER_OFF && ac_power->phase != AC_POWER_ON) {
        ac_power->phase_start_ms = now_ms;
    }
}

bool ac_power_is_on(const ac_power_t *ac_power) {
    return ac_power->phase == AC_POWER_ON;
}

bool ac_power_busy(const ac_power_t *ac_power) {
    return ac_power->phase != AC_POWER_OFF && ac_power->phase != AC_POWER_ON;
}
