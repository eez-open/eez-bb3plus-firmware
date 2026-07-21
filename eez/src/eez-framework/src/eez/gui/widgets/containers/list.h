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
    int startPosition = 0;
    int count;
    int pixelOffset;
    int renderedPixelOffset = 0;
    bool touchScrollable;
    // list data doesn't support DATA_OPERATION_YT_DATA_GET_SIZE, ..., so
    // startPosition is not taken from the data but kept here (set by touch scroll)
    bool localPosition;
    int maxPosition;
    // scroll indicator drawn in the last frame (w == 0 if not drawn)
    Rect renderedScrollIndicator = {};
    // render() was called in this frame
    bool rendered = false;

    bool updateState() override;
    void enumChildren() override;
    void render() override;
};

////////////////////////////////////////////////////////////////////////////////
// Touch (kinetic) scrolling of the List widget.
//
// If list data supports DATA_OPERATION_YT_DATA_GET_SIZE, _GET_PAGE_SIZE,
// _GET_POSITION and _SET_POSITION (same as for the ScrollBar widget), the
// list is scrollable when size > page size and the position is kept in the data.
// Otherwise (YT_DATA_GET_SIZE returns undefined value), the list is scrollable
// when its items don't fit inside the list and the position is kept in the
// list widget state. The list is dragged with a finger, keeps moving after
// a flick, and comes to rest aligned to an item. If the item is exactly as
// big as the list, a single flick moves by one item only. If scrollable lists
// are nested, the innermost list that scrolls in the direction in which the
// finger moved takes the touch.

// scrollable lists that enclose the widget currently visited by forEachWidget
extern ScrollLists g_findEnclosingScrollLists;

bool isTouchScrollableList(const WidgetCursor &widgetCursor);

// Called on touch down with the scrollable lists under the finger (can be empty).
// Returns true if the touch caught the list while it was still moving: the
// touch then belongs to the list from the start.
bool touchScrollBegin(const ScrollLists &lists, const Event &touchEvent);

// Called on touch move while the touch still belongs to the widget pressed at touch down.
// Returns true once the finger moved far enough along one of the lists to start the scroll.
bool touchScrollShouldCapture(const Event &touchEvent);

// Touch function of the list after it captured the touch.
void touchScrollOnTouch(const WidgetCursor &widgetCursor, Event &touchEvent);

// Called on touch up if the list did not capture the touch.
void touchScrollEnd();

// Finger is down on a scrollable list, but hasn't moved far enough yet to start the scroll.
bool isTouchScrollPending();

// List is dragged with a finger. Touch driver can report the release without
// debounce delay, so the list continues to move as soon as the finger is lifted.
bool isTouchScrollDragging();

const WidgetCursor &getTouchScrollList();

// Called once per frame.
void touchScrollTick();

} // namespace gui
} // namespace eez
