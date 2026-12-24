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

// The user switches 1-4, true while pressed. Set by the IO expander on CM5
// (cm5/ioexp.cpp) and by the page of the web simulator, always false in the PC
// simulator.
extern bool g_userSwitchPressed[4];

class Button {
public:
    Button();

    void tick(bool buttonPressed);

    bool isPressed();
    bool isClicked();
    bool isLongPressed();

private:
    bool m_previousButtonState;
    uint32_t m_buttonPressedAtTick;

    bool m_longPressDetected;

    bool m_pressedEvent;
    bool m_clickedEvent;
    bool m_longPressedEvent;
};

} // namespace platform
} // namespace eez
