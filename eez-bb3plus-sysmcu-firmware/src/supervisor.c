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

#include <string.h>

#include "supervisor.h"
#include "sysmcu_protocol.h"

void supervisor_init(supervisor_t *s, uint32_t now) {
	memset(s, 0, sizeof(*s));
	s->init_tick = now;
}

static bool is_host_alive(const supervisor_t *s, uint32_t now) {
	return s->frame_received && now - s->last_frame_tick < SUPERVISOR_HOST_ALIVE_MS;
}

static void start_power_off(supervisor_t *s, const supervisor_inputs_t *inputs, uint32_t now) {
	s->power_off = true;
	s->power_off_tick = now;
	s->power_switch = inputs->power_switch_off ? SUPERVISOR_SWITCH_OFF : SUPERVISOR_SWITCH_ON;
}

void supervisor_on_frame(supervisor_t *s, bool is_data_frame, uint32_t host_flags, const supervisor_inputs_t *inputs, uint32_t now) {
	s->frame_received = true;
	s->last_frame_tick = now;

	if (!is_data_frame) {
		return;
	}

	if ((host_flags & SYSMCU_HOST_WATCHDOG) != 0) {
		if (s->watchdog_frames < SUPERVISOR_WATCHDOG_ARM_FRAMES) {
			s->watchdog_frames++;
		}
	} else {
		s->watchdog_frames = 0;
	}

	if ((host_flags & SYSMCU_HOST_POWER_OFF) != 0) {
		s->host_power_off = true;
		if (!s->power_off) {
			start_power_off(s, inputs, now);
		}
	}

	// off while the host runs: Linux uses the LED for something else
	if (inputs->has_cm5_led && !inputs->cm5_led && !s->power_off) {
		s->led_unusable = true;
	}
}

static bool is_cm5_off(supervisor_t *s, const supervisor_inputs_t *inputs, uint32_t now) {
	if (is_host_alive(s, now)) {
		s->led_off = false;
		return false;
	}

	// also without a frame since power up: the CM5 that is off is never
	// switched on by the CM5 power button
	if (inputs->has_cm5_led && !s->led_unusable) {
		if (inputs->cm5_led) {
			s->led_off = false;
			return false;
		}
		if (!s->led_off) {
			s->led_off = true;
			s->led_off_tick = now;
		}
		return now - s->led_off_tick >= SUPERVISOR_CM5_OFF_MS;
	}

	return s->host_power_off && now - s->last_frame_tick >= SUPERVISOR_CM5_OFF_NO_LED_MS;
}

static uint32_t watchdog_tick(supervisor_t *s, uint32_t now) {
	// an orderly power off isn't a lost host: the host has switched the
	// outputs off
	if (s->watchdog_frames < SUPERVISOR_WATCHDOG_ARM_FRAMES || s->host_power_off || now - s->last_frame_tick < SUPERVISOR_HOST_LOST_MS) {
		return 0;
	}

	// once, until the host runs again
	s->watchdog_frames = 0;
	s->host_lost_count++;
	return SUPERVISOR_ACTION_RESET_MODULES;
}

// The switch was switched ON and OFF again.
static bool power_switch_again(supervisor_t *s, const supervisor_inputs_t *inputs) {
	if (inputs->power_switch_off) {
		if (s->power_switch == SUPERVISOR_SWITCH_ON_AGAIN) {
			return true;
		}
		s->power_switch = SUPERVISOR_SWITCH_OFF;
	} else if (s->power_switch == SUPERVISOR_SWITCH_OFF) {
		s->power_switch = SUPERVISOR_SWITCH_ON_AGAIN;
	}
	return false;
}

// The end of the power off: the power is cut, or the standby if it can't be.
static uint32_t cut_power(supervisor_t *s, const supervisor_inputs_t *inputs) {
	if (inputs->power_can_be_cut) {
		s->power_cut = true;
		return SUPERVISOR_ACTION_CUT_POWER;
	}
	s->standby = true;
	return SUPERVISOR_ACTION_STANDBY;
}

// The CM5 has shut down: the power is cut with the beep, or the standby.
static uint32_t cut_power_cm5_off(supervisor_t *s, const supervisor_inputs_t *inputs) {
	uint32_t actions = cut_power(s, inputs);
	return (actions & SUPERVISOR_ACTION_CUT_POWER) != 0 ? actions | SUPERVISOR_ACTION_BEEP : actions;
}

static uint32_t standby_tick(supervisor_t *s, const supervisor_inputs_t *inputs) {
	if (inputs->power_can_be_cut) {
		// the CM5 is off since the standby
		return cut_power_cm5_off(s, inputs);
	}
	if (!inputs->encoder_pressed) {
		s->encoder_released = true;
	} else if (s->encoder_released) {
		// SYSMCU is reset
		s->power_cut = true;
		return SUPERVISOR_ACTION_RESTART;
	}
	return 0;
}

static uint32_t power_off_tick(supervisor_t *s, const supervisor_inputs_t *inputs, uint32_t now) {
	if (s->power_cut) {
		return 0;
	}

	if (s->standby) {
		return standby_tick(s, inputs);
	}

	// also before the request, the CM5 can be off already
	bool cm5_off = is_cm5_off(s, inputs, now);

	if (!s->power_off) {
		if (!inputs->power_switch_off) {
			return 0;
		}
		start_power_off(s, inputs, now);
		if (cm5_off) {
			return cut_power_cm5_off(s, inputs);
		}
		// with the LED a running CM5 is always shut down, also at startup
		if (!inputs->has_cm5_led && !s->frame_received && now - s->init_tick < SUPERVISOR_STARTUP_MS) {
			return cut_power(s, inputs);
		}
		return 0;
	}

	uint32_t elapsed = now - s->power_off_tick;

	// tracked in every tick
	bool switched_again = power_switch_again(s, inputs);

	if (cm5_off) {
		return cut_power_cm5_off(s, inputs);
	}

	// the CM5 may still run: no beep
	if (switched_again || elapsed >= SUPERVISOR_POWER_OFF_TIMEOUT_MS) {
		return cut_power(s, inputs);
	}

	if (!s->host_power_off && !s->button_pressed && elapsed >= (is_host_alive(s, now) ? SUPERVISOR_TAKE_REQUEST_MS : SUPERVISOR_PRESS_BUTTON_MS)) {
		s->button_pressed = true;
		return SUPERVISOR_ACTION_PRESS_CM5_BUTTON;
	}

	return 0;
}

uint32_t supervisor_tick(supervisor_t *s, const supervisor_inputs_t *inputs, uint32_t now) {
	return watchdog_tick(s, now) | power_off_tick(s, inputs, now);
}
