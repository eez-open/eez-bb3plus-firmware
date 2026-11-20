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
 * The cooling fan, driven by the EMC2301 fan controller (I2C1).
 *
 * The CM5 decides the fan level and sends it in every data frame
 * (SYSMCU_Data fan_request). Until the first request the fan runs at
 * FAN_POWER_UP_LEVEL. When the requests stop for FAN_LINK_LOST_TIMEOUT_MS
 * (the BB3+ application doesn't run) the fan goes to FAN_LINK_LOST_LEVEL.
 */

#ifndef FAN_H
#define FAN_H

#include <stdbool.h>
#include <stdint.h>

#define FAN_POWER_UP_LEVEL 10 // percent
#define FAN_LINK_LOST_LEVEL 50 // percent
#define FAN_LINK_LOST_TIMEOUT_MS 3000

void fan_init(void);
void fan_tick(void);

// the level from a data frame, 0..100 percent
void fan_on_request(uint32_t level);

// SYSMCU_STATUS_FAN_* bits
uint32_t fan_status(void);
// the level the fan is driven at now, percent
uint32_t fan_level(void);
// the measured speed, 0 when the fan doesn't turn
uint32_t fan_rpm(void);

#endif /* FAN_H */
