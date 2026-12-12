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
 * The BB3+ application sends the level in every data frame (SYSMCU_Data
 * backlight): 0 while it doesn't show its own frames yet, while the display is
 * off and when it quits. The backlight is off at the start, and off again when
 * the frames stop for BACKLIGHT_LINK_LOST_TIMEOUT_MS (the BB3+ application
 * doesn't run). The firmware update frames keep it as it is: BB3+ shows the
 * progress of the update meanwhile.
 */

#ifndef BACKLIGHT_H
#define BACKLIGHT_H

#include <stdint.h>

#define BACKLIGHT_LINK_LOST_TIMEOUT_MS 3000

// TIM1 is initialized, the backlight is off
void backlight_init(void);
void backlight_tick(void);

// a frame came from the host
void backlight_on_frame(void);
// the level from a data frame, 0..100 percent
void backlight_on_request(uint32_t level);

#endif /* BACKLIGHT_H */
