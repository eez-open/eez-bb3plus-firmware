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

#include <stdint.h>

#include <eez/core/encoder.h>

namespace eez {
namespace platform {
namespace encoder {

static const uint8_t MAX_MOVING_SPEED = 10;
static const uint8_t MIN_MOVING_SPEED = 1;
static const uint8_t DEFAULT_MOVING_DOWN_SPEED = 8;
static const uint8_t DEFAULT_MOVING_UP_SPEED = 6;

void read(int &counter, bool &clicked);

// Turning speed in detents per second when the last counts came, slow (below
// 6) for the first counts after a pause or a change of direction.
float getSpeed();

void write(int counter, bool clicked);
void setButtonState(bool pressed);

// the switch of a remote GUI (DISPlay:ENCoder:SWITch), any thread: pressed
// with the switch on the front panel, its press is a click
void setRemoteButtonState(bool pressed);

#if defined(EEZ_PLATFORM_CM5_RASPI)
void write(int counter);
#endif

bool isButtonPressed();

} // namespace encoder
} // namespace platform
} // namespace eez
