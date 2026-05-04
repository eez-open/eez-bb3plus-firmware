/*
* EEZ Middleware
* Copyright (C) 2015-present, Envox d.o.o.
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.

* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.

* You should have received a copy of the GNU General Public License
* along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <eez/conf-internal.h>

#if defined(EEZ_PLATFORM_STM32)

#include <bb3/mcu/button.h>

#include <gpio.h>

#include <bb3/system.h>

#define CONF_DEBOUNCE_THRESHOLD_TIME 10 // 10 ms
#define CONF_GUI_LONG_TOUCH_TIMEOUT 1000 // 1 sec

namespace eez {
namespace mcu {

Button::Button(bool *buttonState, bool detectLongPress) 
    : m_buttonState(buttonState)
    , m_detectLongPress(detectLongPress)
    , m_buttonPinStateChangedTick(0)
    , m_btnIsDown(false)
	, m_longPressDetected(false)
{
}

bool Button::isClicked() {
    if (*m_buttonState) {
        if (!m_btnIsDown) {
            m_buttonPinStateChangedTick = millis();
            m_btnIsDown = true;
            m_longPressDetected = false;
            return m_detectLongPress ? false : true;
        }
    } else {
        if (m_btnIsDown) {
            m_btnIsDown = false;
            return m_detectLongPress && !m_longPressDetected ? true : false;
        }
    }
    return false;
}

bool Button::isLongPress() {
	if (m_btnIsDown && !m_longPressDetected) {
		int32_t diff = millis() - m_buttonPinStateChangedTick;
		if (diff > CONF_GUI_LONG_TOUCH_TIMEOUT) {
			m_longPressDetected = true;
			return true;
		}
	}
    return false;
}

bool Button::isPressed() {
    return m_btnIsDown;
}

} // namespace mcu
} // namespace eez

#endif // EEZ_PLATFORM_STM32