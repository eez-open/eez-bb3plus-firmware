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

#pragma once

namespace eez {
namespace platform {

// Power off with the power switch: SYSMCU requests it (SYSMCU_STATUS_POWER_OFF),
// BB3+ shuts down and powers off Linux (powerOff() of platform.h). In tick() of
// the control thread.
void power_tick();

// The option --tell-power-off, instead of BB3+: tells SYSMCU that Linux is being
// powered off. The exit code of the process.
int tellPowerOff();

} // namespace platform
} // namespace eez
