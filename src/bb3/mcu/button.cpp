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

#include <eez/conf-internal.h>

#include <stdio.h>

#include <bb3/mcu/button.h>
#include <bb3/system.h>

#define CONF_DEBOUNCE_THRESHOLD_TIME 10 // 10 ms
#define CONF_GUI_LONG_TOUCH_TIMEOUT 1000 // 1 sec

namespace eez {
namespace mcu {

Button::Button() 
    : m_previousButtonState(false)
    , m_buttonPressedAtTick(0)
	, m_longPressDetected(false)
    , m_pressedEvent(false)
    , m_clickedEvent(false)
    , m_longPressedEvent(false)
{
}

void Button::tick(bool buttonState) {
    if (buttonState) {
        if (m_previousButtonState) {
            // detect LONG PRESS
            if (!m_longPressDetected) {
                int32_t diff = millis() - m_buttonPressedAtTick;
                if (diff > CONF_GUI_LONG_TOUCH_TIMEOUT) {
                    m_longPressDetected = true;
                    m_longPressedEvent = true;
                }
            }
        } else {
            // button state changed from RELEASED to PRESSED
            m_buttonPressedAtTick = millis();
            m_pressedEvent = true;
            m_clickedEvent = false;
        }
    } else {
        if (m_previousButtonState) {
            // button state changed from PRESSED to RELEASED
            m_pressedEvent = false;
            m_clickedEvent = !m_longPressDetected;
            m_longPressedEvent = false;

            m_longPressDetected = false;
        }
    }

    m_previousButtonState = buttonState;
}

bool Button::isPressed() {
    bool event = m_pressedEvent;
    m_pressedEvent = false;
    return event;
}

bool Button::isClicked() {
    bool event = m_clickedEvent;
    m_clickedEvent = false;
    return event;
}

bool Button::isLongPressed() {
    bool event = m_longPressedEvent;
    m_longPressedEvent = false;
    return event;
}

} // namespace mcu
} // namespace eez
