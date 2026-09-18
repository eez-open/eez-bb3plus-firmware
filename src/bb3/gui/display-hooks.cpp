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

#include <eez/core/os.h>

#include <eez/gui/gui.h>

#include <bb3/firmware.h>
#include <bb3/persist_conf.h>
#include <bb3/gui/document.h>

namespace eez {
namespace gui {
namespace display {

uint8_t getDisplayBackgroundLuminosityStepHook() {
	return persist_conf::devConf.displayBackgroundLuminosityStep;
}

uint8_t getSelectedThemeIndexHook() {
	// /config.txt can be edited by hand
	auto themeIndex = persist_conf::devConf.selectedThemeIndex;
	return themeIndex < getThemesCount() ? themeIndex : THEME_ID_DARK;
}

// BB3+ has no display brightness control yet: the brightness is only stored
// (persist_conf::setDisplayBrightness) and updateBrightness does nothing. The
// start hooks turn the display on and off at once (no TURNING_ON/TURNING_OFF
// state), so the tick hooks are not called.

void turnOnDisplayStartHook() {
   g_displayState = ON;
}

void turnOnDisplayTickHook() {
}

void updateBrightness() {
}

void turnOffDisplayStartHook() {
    g_displayState = OFF;
}

void turnOffDisplayTickHook() {
}

} // namespace display
} // namespace gui
} // namespace eez
