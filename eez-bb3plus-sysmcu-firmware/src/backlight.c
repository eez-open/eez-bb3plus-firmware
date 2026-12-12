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

#include "main.h"

#include <stdbool.h>

#include "backlight.h"

extern TIM_HandleTypeDef htim1;

static uint32_t level; // percent, what the PWM is set to
static uint32_t frame_tick;
static bool frame_received;

static void write_level(uint32_t new_level) {
	if (new_level > 100) {
		new_level = 100;
	}
	if (new_level == level) {
		return;
	}
	level = new_level;
	uint32_t max = __HAL_TIM_GET_AUTORELOAD(&htim1);
	__HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_2, level * max / 100);
}

void backlight_init(void) {
	level = 0;
	__HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_2, 0);
	HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_2);
}

void backlight_on_frame(void) {
	frame_tick = HAL_GetTick();
	frame_received = true;
}

void backlight_on_request(uint32_t new_level) {
	write_level(new_level);
}

void backlight_tick(void) {
	if (frame_received && HAL_GetTick() - frame_tick >= BACKLIGHT_LINK_LOST_TIMEOUT_MS) {
		frame_received = false;
		write_level(0);
	}
}
