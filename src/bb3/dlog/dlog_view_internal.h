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

// The view model of the "dlog_view" page (dlog_view.cpp) as the GUI handlers
// (dlog_view_gui.cpp) use it. Only these two files include it.

#include <bb3/dlog/dlog_view.h>

namespace eez {
namespace dlog_view {

// The YT graph size now, see the page layout in dlog_view.h: the drawer and
// the docked legend make it smaller.
extern int g_viewWidth;
extern int g_viewHeight;
extern int g_numHorzDivisions;
static const int NUM_VERT_DIVISIONS = 6;

// the opened file
extern Recording g_dlogFile;

// incremented when loadBlockElements loaded more of the file view
extern uint32_t g_refreshCounter;

// The bookmarks of the file: a page of them is loaded (loadBookmarks), from
// g_bookmarksScrollPosition. g_visibleBookmarks marks the screen columns with
// a bookmark.
static const uint32_t BOOKMARKS_PER_PAGE = 8;
struct Bookmark {
	uint32_t position;
	const char *text;
};
extern Bookmark *g_bookmarks;
extern uint32_t g_selectedBookmarkIndex;
extern uint32_t g_bookmarksScrollPosition;
extern uint32_t g_loadedBookmarksScrollPosition;
extern uint8_t *g_visibleBookmarks;

// the first row (screen column of the zoomed file view) on the screen
uint32_t getPosition(Recording &recording);
float getDuration(Recording &recording);
int getNumVisibleDlogValues(const Recording &recording);

void adjustXAxisOffset(Recording &recording);
void changeXAxisOffset(Recording &recording, double xAxisOffset);
void changeXAxisDiv(Recording &recording, double xAxisDiv);

// the min and the max of the column on the screen
void getRangeOfScreenData(Recording &recording, int dlogValueIndex, float &totalMin, float &totalMax);
// the visible columns one above the other, each in its range
void autoScale(Recording &recording);
// the visible columns one above the other, each in the range of its values
// on the screen
void scaleToFit(Recording &recording);

uint8_t *getLiveVisibleBookmarks();
// selects the bookmark nearest to the cursor
void findNearestBookmark();
void setBookmarksScrollPosition(uint32_t scrollPosition);

} // namespace dlog_view
} // namespace eez
