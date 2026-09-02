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

namespace eez::cm5 {

bool initLayerShellDisplay(int width, int height);
void presentLayerShellDisplay(const uint32_t *pixels, int width, int height);
// transfers only the rectangle (x, y, w, h) of pixels, rest of the screen keeps the previous frame
void presentLayerShellDisplay(const uint32_t *pixels, int width, int height, int x, int y, int w, int h);
void pollLayerShellDisplay();

} // namespace eez::cm5