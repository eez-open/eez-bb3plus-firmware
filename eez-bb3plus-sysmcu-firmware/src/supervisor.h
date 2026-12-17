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
 * Supervision of the host (BB3+ on the CM5): the power off sequence, and the
 * reset of the modules when the host is lost. Only the decisions, portable C
 * without dependencies: main.c reads the pins and does the actions, and the
 * unit tests of BB3+ (tests/unit/supervisor_test.cpp at the top of the
 * repository) run it on a PC.
 *
 * Power off, requested with the power switch (or button):
 *
 *   1. The status bit SYSMCU_STATUS_POWER_OFF tells the host. BB3+ saves,
 *      switches the outputs off, starts the power off of Linux and sends
 *      SYSMCU_HOST_POWER_OFF.
 *   2. If the host doesn't take the request (it isn't running, or it hangs),
 *      the CM5 power button is pressed: Linux powers off.
 *   3. The power is cut when the CM5 is off, with a beep, at the latest
 *      after SUPERVISOR_POWER_OFF_TIMEOUT_MS (without the beep).
 *
 * The host can also start it (Shutdown in BB3+) by sending
 * SYSMCU_HOST_POWER_OFF. The power is cut at once if the CM5 is off (its power
 * LED, r1B3 and later), if it is switched ON and OFF again during the sequence
 * (the button is pressed again), and on a board without the LED if the switch
 * is OFF at startup. With the LED a running CM5 is always shut down first.
 *
 * Standby: the hardware holds the power while the power switch is ON (while the
 * button is pressed, or its test jumper is inserted), it can't be cut then. This
 * is so when the host has started the power off and the switch stays ON. SYSMCU
 * releases SOFT_PWR, so the hardware cuts the power when the switch goes OFF,
 * until then an encoder press starts the instrument again.
 *
 * Host lost: the host sends SYSMCU_HOST_WATCHDOG in every frame while the
 * modules must not run without it. When the frames then stop for
 * SUPERVISOR_HOST_LOST_MS, the modules are reset, so their outputs go off, and
 * main.c switches the AC power of the modules off (ac_power.h). A
 * frame without the bit ends the watch: the host is starting or it has shut
 * down in order.
 */

#ifndef SUPERVISOR_H
#define SUPERVISOR_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// the modules are reset when no frame came for so long
#define SUPERVISOR_HOST_LOST_MS 5000u
// so many frames in a row must have SYSMCU_HOST_WATCHDOG before it is effective
#define SUPERVISOR_WATCHDOG_ARM_FRAMES 30u

// a board without the LED: the switch is OFF at startup when requested within
// this time, without a frame
#define SUPERVISOR_STARTUP_MS 3000u
// the power is cut at the latest so long after the request
#define SUPERVISOR_POWER_OFF_TIMEOUT_MS 30000u
// the host runs if a frame came within this time
#define SUPERVISOR_HOST_ALIVE_MS 1000u
// how long a running host has to take the request
#define SUPERVISOR_TAKE_REQUEST_MS 5000u
// when the host doesn't run: the CM5 power button isn't pressed sooner, it
// would switch on a CM5 that is off
#define SUPERVISOR_PRESS_BUTTON_MS 1500u
// the CM5 is off when its power LED output is low for so long, without a
// frame
#define SUPERVISOR_CM5_OFF_MS 1000u
// a board without the power LED input: the CM5 is taken as off so long after
// the last frame of a host that has taken the request
#define SUPERVISOR_CM5_OFF_NO_LED_MS 15000u

// the actions of supervisor_tick
#define SUPERVISOR_ACTION_RESET_MODULES    (1u << 0)
#define SUPERVISOR_ACTION_PRESS_CM5_BUTTON (1u << 1)
#define SUPERVISOR_ACTION_CUT_POWER        (1u << 2)
// with SUPERVISOR_ACTION_CUT_POWER when the CM5 has shut down: the beep that
// tells the user the power off has ended. Not when the power is cut while the
// CM5 may still run (the switch ON and OFF again, the timeout, the switch OFF
// at the startup of a board without the LED).
#define SUPERVISOR_ACTION_BEEP             (1u << 3)
// the CM5 is off, but the power can't be cut now: the module power off
#define SUPERVISOR_ACTION_STANDBY          (1u << 4)
// from the standby: start the CM5, SYSMCU and the modules again
#define SUPERVISOR_ACTION_RESTART          (1u << 5)

typedef struct {
	// the power switch is OFF, the button was pressed (debounced)
	bool power_switch_off;
	// the hardware doesn't hold the power
	bool power_can_be_cut;
	bool encoder_pressed;
	// the board has the CM5 power LED input (r1B3 and later), and if the LED is
	// on: LED_nPWR of the CM5 is high while it runs, low when it is off
	bool has_cm5_led;
	bool cm5_led;
} supervisor_inputs_t;

// the power switch during the power off
typedef enum {
	SUPERVISOR_SWITCH_ON, // the host has started the power off
	SUPERVISOR_SWITCH_OFF,
	SUPERVISOR_SWITCH_ON_AGAIN
} supervisor_switch_t;

typedef struct {
	uint32_t init_tick;

	bool frame_received; // since power up
	uint32_t last_frame_tick;

	// watchdog
	uint32_t watchdog_frames; // in a row with SYSMCU_HOST_WATCHDOG
	uint32_t host_lost_count;

	// power off
	bool power_off;
	uint32_t power_off_tick;
	bool host_power_off; // the host has sent SYSMCU_HOST_POWER_OFF
	bool button_pressed;
	supervisor_switch_t power_switch;
	bool standby;
	bool encoder_released; // since the standby
	bool power_cut;

	// the CM5 power LED output was off while the host ran, it can't be used
	// (Linux can use the LED for something else)
	bool led_unusable;
	bool led_off;
	uint32_t led_off_tick;
} supervisor_t;

void supervisor_init(supervisor_t *s, uint32_t now);

// A valid frame from the host: a data frame with its flags (SYSMCU_HOST_*), or
// a firmware update frame (is_data_frame is false, host_flags is ignored).
void supervisor_on_frame(supervisor_t *s, bool is_data_frame, uint32_t host_flags, const supervisor_inputs_t *inputs, uint32_t now);

// Returns SUPERVISOR_ACTION_*, each once.
uint32_t supervisor_tick(supervisor_t *s, const supervisor_inputs_t *inputs, uint32_t now);

// SYSMCU_STATUS_POWER_OFF
static inline bool supervisor_is_power_off(const supervisor_t *s) {
	return s->power_off;
}

#ifdef __cplusplus
}
#endif

#endif /* SUPERVISOR_H */
