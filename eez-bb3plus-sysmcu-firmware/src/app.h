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
 * The SYSMCU application (src/main.c). main() of the generated Core/Src/main.c
 * calls these in its USER CODE sections, in this order. Not main.h: that name
 * is the generated Core/Inc/main.h, which the files of src include.
 */

#ifndef APP_H
#define APP_H

#include <stdbool.h>

// first in main(), before HAL_Init()
void app_start(void);

// with I2C1 initialized, before the GPIO initialization
void app_detect_board_revision(void);
bool app_board_is_r1b2(void);

// MX_GPIO_Init() as it was generated for R1B2, see board_rev.h
void MX_GPIO_Init_R1B2(void);

// right after the GPIO initialization, which drives CM5_BOOT0 low
void app_gpio_init_done(void);

// after the initialization of the peripherals
void app_init(void);

// in the main loop
void app_tick(void);

#endif /* APP_H */
