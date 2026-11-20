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

// The IO port on the CM5 GPIOs (io_port.cpp); the rest of its interface is in
// bb3/platform/platform.h.

namespace eez {
namespace platform {

static const unsigned NO_GPIO = 0xFFFFFFFF;

// Requests the GPIO lines of the pins, the outputs low. A pin whose line
// can't be requested is unavailable (isPinAvailable), the error is logged.
void io_port_init();

// The RP1 GPIO of a pin (io_pins.h) on this mainboard, NO_GPIO if the pin
// isn't used (the revision of the mainboard isn't known); after io_port_init.
unsigned io_port_getGpio(int pin);

} // namespace platform
} // namespace eez
