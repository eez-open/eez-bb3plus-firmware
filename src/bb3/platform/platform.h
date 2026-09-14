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

// The platform layer: the CM5 hardware (src/cm5/platform.cpp) or the simulator
// (src/bb3/platform/simulator/platform.cpp). Each platform also implements
// getConfFilePath (eez/fs/fs.h), the location of the BB3+ files.

namespace eez {
namespace platform {

// At the start of the boot, before the configuration is loaded. CM5: SYSMCU
// (the first frame says which slots are empty), IO expander and touch.
// Simulator: the module libraries.
void init();

// In tick() of the control thread. CM5: SYSMCU frames and the user switches.
void tick();

// The IO pins (io_pins.h: DIN1, DIN2, DOUT1, DOUT2), 1 is high. CM5: not
// connected yet (inputs read 0). Simulator: the inputs are set with
// SIMulator:PIN1/PIN2, the outputs are kept for the queries.
int readPin(int pin);
void writePin(int pin, int state);

} // namespace platform
} // namespace eez
