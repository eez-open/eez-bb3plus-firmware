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
namespace gui {

// The BB3+ display (the display size of the project; DISPLAY_WIDTH and
// DISPLAY_HEIGHT of the simulator are the size of its window) and the working
// area of the pages: the display above the page bar at the bottom of the
// settings pages (the page bar doesn't move when the working area slides).
static const int SCREEN_WIDTH = 800;
static const int SCREEN_HEIGHT = 480;
static const int STATUS_LINE_HEIGHT = 56;
static const int WORKING_AREA_HEIGHT = SCREEN_HEIGHT - STATUS_LINE_HEIGHT;

extern const Rect g_workingAreaRect;

void animateSlideUp();
void animateSlideDown();
void animateSlideLeft();
void animateSlideRight();
void animateFadeOutFadeIn();
void animateFadeOutFadeIn(const Rect &rect);

} // namespace gui
} // namespace eez
