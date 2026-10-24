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

#include <eez/core/os.h>

namespace eez {

// Milliseconds of the monotonic clock, the 64-bit variant of millis() (the same
// clock), for timeouts that must not wrap.
uint64_t monotonicMilliseconds();

const char *getSerialNumber();

// CM5: the revision of the Raspberry Pi CM5 (from the model in the device
// tree, e.g. "1.0" of "Raspberry Pi Compute Module 5 Rev 1.0"), "unknown" if
// not found; the simulator: "N/A".
const char *getCpuRevision();

} // namespace eez
