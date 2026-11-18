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

// The display for the push port subscription SUBScribe:DISPlay (FRAME_DISPLAY
// of push_protocol.h). While a connection has the subscription, the GUI thread
// keeps a copy of the newest frame of the display; the push thread compares it
// with what a client has and sends the parts that changed (DisplayStream).

#pragma once

#include <stdint.h>

#include <string>
#include <vector>

#include <eez/gui/display.h>

namespace eez {
namespace push {

// g_hooks.onDisplayFrame (GUI thread)
void onDisplayFrame(VideoBuffer frame, bool changed);

// The display subscriptions changed: numSubscribers connections have one
// now, newSubscriber if one of them is new (it needs a frame also if the
// display doesn't change).
void setDisplaySubscribers(int numSubscribers, bool newSubscriber);

// the connections with the display subscription (any thread)
int getDisplaySubscribers();

// What a client with the display subscription has (push thread).
class DisplayStream {
public:
    // the next frame is all of the display
    void reset();

    // The payload of FRAME_DISPLAY: the rectangles of the newest frame that
    // differ from the frame the client has. False if there is nothing to
    // send: no frame yet, or the newest frame is the same.
    bool makeFrame(std::string &payload);

private:
    // the pixels the client has (as the frame buffer), empty: none
    std::vector<uint32_t> m_image;
    int m_width = 0;
    int m_height = 0;
    uint32_t m_frameNumber = 0;
    uint8_t m_flags = 0;
};

} // namespace push
} // namespace eez
