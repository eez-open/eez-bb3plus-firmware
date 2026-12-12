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
 * The backlight of the TFT display, PWM on TFT_BRIGHTNESS (PC9, TIM1 CH2).
 *
 * The BB3+ application sends in every data frame (SYSMCU_Data backlight)
 * whether the backlight is on and the brightness, 0..100 percent: off until the
 * control thread runs, while the display is off and when it quits. The
 * brightness is a percent of the range from BACKLIGHT_MIN_PWM to the full PWM,
 * so the display can be read at any brightness. The backlight is off at the
 * start, and off again when the frames stop for BACKLIGHT_LINK_LOST_TIMEOUT_MS
 * (the BB3+ application doesn't run). The firmware update frames keep it as it
 * is: BB3+ shows the progress of the update meanwhile.
 */

#ifndef BACKLIGHT_H
#define BACKLIGHT_H

#include <stdbool.h>
#include <stdint.h>

#define BACKLIGHT_LINK_LOST_TIMEOUT_MS 3000

// the PWM duty cycle in percent at the brightness 0
#define BACKLIGHT_MIN_PWM 10

// TIM1 is initialized, the backlight is off
void backlight_init(void);
void backlight_tick(void);

// a frame came from the host
void backlight_on_frame(void);
// the request of a data frame: on or off, the brightness 0..100 percent
void backlight_on_request(bool on, uint32_t brightness);

#endif /* BACKLIGHT_H */
