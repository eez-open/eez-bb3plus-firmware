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

/** @page conf_h Configuration
@brief Compile time configuration.
This file is used to define compile time configuration options.
*/

// clang-format off

#pragma once

/// Maximum number of channels existing.
#define CH_MAX 6

/// Min. delay between power down and power up.
#define MIN_POWER_UP_DELAY 5

/// Default calibration password.
#define CALIBRATION_PASSWORD_DEFAULT "eezbb3"

/// The default OTP of the SYSMCU temperature sensor (the mainboard)
#define OTP_SYSMCU_DEFAULT_STATE 1
#define OTP_SYSMCU_DEFAULT_DELAY 30.0f
#define OTP_SYSMCU_DEFAULT_LEVEL 70.0f

/// The default OTP of the CM5 temperature sensor (the CPU, it slows down
/// itself from 85 oC)
#define OTP_CM5_DEFAULT_STATE 1
#define OTP_CM5_DEFAULT_DELAY 30.0f
#define OTP_CM5_DEFAULT_LEVEL 90.0f

/// Default channel OTP delay
#define OTP_CH_DEFAULT_DELAY 30.0f

