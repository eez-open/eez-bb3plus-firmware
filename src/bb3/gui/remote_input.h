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

// The input of a remote GUI (DISPlay:TOUCh, :ENCoder, :ENCoder:SWITch,
// :SWITch): the touch of the display, the encoder and its switch, the user
// switches, as on the front panel. What a SCPI connection pressed is released
// when the connection closes (onConnectionClosed), as if the finger was
// lifted. The functions are for any thread.

#pragma once

#include <stdint.h>

#include <scpi/scpi.h>

namespace eez {
namespace gui {
namespace remote_input {

static const int NUM_USER_SWITCHES = 4;

// the size of the display, the range of the touch coordinates; 0 until the
// GUI shows the display (the start)
int getDisplayWidth();
int getDisplayHeight();

// x, y in display coordinates
void touch(scpi_t *context, int x, int y, bool pressed);

// positive: clockwise
void turnEncoder(int steps);

void setEncoderSwitch(scpi_t *context, bool pressed);

// index 0 - 3: the user switch 1 - 4
void setUserSwitch(scpi_t *context, int index, bool pressed);

// what the connection of the context pressed is released
void onConnectionClosed(scpi_t *context);

// The user switch is pressed (GUI thread, once per tick): a press is read at
// least once, also if it is released before.
bool readUserSwitch(int index);
// the state now, any thread
bool isUserSwitchPressed(int index);

// the icon of the notifications bar (data remote_display_state)
enum RemoteDisplayState {
    REMOTE_DISPLAY_NONE,
    // a connection has the display subscription (SUBScribe:DISPlay)
    REMOTE_DISPLAY_VIEWED,
    // remote input in the last REMOTE_INPUT_SHOWN_MS
    REMOTE_DISPLAY_CONTROLLED
};
static const uint32_t REMOTE_INPUT_SHOWN_MS = 3000;

RemoteDisplayState getRemoteDisplayState();

} // namespace remote_input
} // namespace gui
} // namespace eez
