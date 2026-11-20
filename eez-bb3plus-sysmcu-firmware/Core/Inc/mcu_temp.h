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
 * The temperature of the SYSMCU chip (the internal temperature sensor of the
 * STM32G071 on ADC1, with the factory calibration values), the temperature
 * of the mainboard.
 */

#ifndef MCU_TEMP_H
#define MCU_TEMP_H

#include <stdbool.h>
#include <stdint.h>

// call after MX_ADC1_Init(), configures ADC1 for the temperature sensor
void mcu_temp_init(void);
void mcu_temp_tick(void);

// false until the first average is ready or when the ADC failed
bool mcu_temp_valid(void);
// in 0.01 degrees Celsius
int32_t mcu_temp_get(void);

#endif /* MCU_TEMP_H */
