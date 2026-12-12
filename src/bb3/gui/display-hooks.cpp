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

#include <math.h>

#include <eez/core/os.h>

#include <eez/gui/gui.h>

#include <bb3/firmware.h>
#include <bb3/persist_conf.h>
#include <bb3/platform/platform.h>
#include <bb3/gui/document.h>

namespace eez {
namespace gui {
namespace display {

uint8_t getSelectedThemeIndexHook() {
	// /config.txt can be edited by hand
	auto themeIndex = persist_conf::devConf.selectedThemeIndex;
	return themeIndex < getThemesCount() ? themeIndex : THEME_ID_DARK;
}

// The backlight (platform::setBacklight) is lit at the stored brightness
// while the display is on: off in the standby and after the display off page
// (DISPlay:STATe OFF) has been shown for a while. The start hooks turn the
// display on and off at once (no TURNING_ON/TURNING_OFF state), so the tick
// hooks are not called.

void updateBrightness() {
    platform::setBacklight(isOn(), persist_conf::devConf.displayBrightness);
}

void turnOnDisplayStartHook() {
    g_displayState = ON;
    updateBrightness();
}

void turnOnDisplayTickHook() {
}

void turnOffDisplayStartHook() {
    g_displayState = OFF;
    updateBrightness();
}

void turnOffDisplayTickHook() {
}

} // namespace display

// the Brightness slider of the display settings, percent
void data_display_brightness(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)persist_conf::devConf.displayBrightness;
    } else if (operation == DATA_OPERATION_SET) {
        int brightness = (int)round(value.toDouble());
        if (brightness < DISPLAY_BRIGHTNESS_MIN) {
            brightness = DISPLAY_BRIGHTNESS_MIN;
        } else if (brightness > DISPLAY_BRIGHTNESS_MAX) {
            brightness = DISPLAY_BRIGHTNESS_MAX;
        }
        if (brightness != persist_conf::devConf.displayBrightness) {
            persist_conf::setDisplayBrightness((uint8_t)brightness);
        }
    }
}

} // namespace gui
} // namespace eez
