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
 * to keep the backlight as it is (until it has set it, and when it only tells
 * SYSMCU about the power off, bb3-plus --tell-power-off), or whether it is on
 * and the brightness, 0..100 percent: off while the display is off and when
 * BB3+ quits and Linux keeps running. The brightness is a percent of the range
 * from BACKLIGHT_MIN_PWM to the full PWM, so the display can be read at any
 * brightness. The backlight is fully on at the start, and
 * stays as it is when the frames stop: the display shows the boot screen of
 * Linux at the power on, and at a power off and a reboot, after BB3+ has ended.
 * It is off in the standby.
 */

#ifndef BACKLIGHT_H
#define BACKLIGHT_H

#include <stdbool.h>
#include <stdint.h>

// the PWM duty cycle in percent at the brightness 0
#define BACKLIGHT_MIN_PWM 10

// TIM1 is initialized, the backlight is fully on
void backlight_init(void);

// the request of a data frame: on or off, the brightness 0..100 percent
void backlight_on_request(bool on, uint32_t brightness);

#endif /* BACKLIGHT_H */
