/*
 * EEZ Modular Firmware
 * Copyright (C) 2021-present, Envox d.o.o.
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

#pragma once

namespace eez {
namespace gui {

struct ListWidget : public Widget {
    AssetsPtr<Widget> itemWidget;
    uint8_t listType; // LIST_TYPE_VERTICAL or LIST_TYPE_HORIZONTAL
    uint8_t gap;
};

struct ListWidgetState : public WidgetState {
    int startPosition;
    int count;
    int pixelOffset;
    int renderedPixelOffset = 0;
    bool touchScrollable;

    bool updateState() override;
    void enumChildren() override;
    void render() override;
};

////////////////////////////////////////////////////////////////////////////////
// Touch (kinetic) scrolling of the List widget.
//
// List data must support DATA_OPERATION_YT_DATA_GET_SIZE, _GET_PAGE_SIZE,
// _GET_POSITION and _SET_POSITION (same as for the ScrollBar widget). The
// list is dragged with a finger, keeps moving after a flick, and comes to
// rest aligned to an item.

// innermost scrollable list that encloses the widget currently visited by forEachWidget
extern WidgetCursor g_findEnclosingScrollList;

bool isTouchScrollableList(const WidgetCursor &widgetCursor);

// Called on touch down with the scrollable list under the finger (or empty cursor).
// Returns true if the touch caught the list while it was still moving: the
// touch then belongs to the list from the start.
bool touchScrollBegin(const WidgetCursor &listWidgetCursor, const Event &touchEvent);

// Called on touch move while the touch still belongs to the widget pressed at touch down.
// Returns true once the finger moved far enough along the list to start the scroll.
bool touchScrollShouldCapture(const Event &touchEvent);

// Touch function of the list after it captured the touch.
void touchScrollOnTouch(const WidgetCursor &widgetCursor, Event &touchEvent);

// Called on touch up if the list did not capture the touch.
void touchScrollEnd();

const WidgetCursor &getTouchScrollList();

// Called once per frame.
void touchScrollTick();

} // namespace gui
} // namespace eez
