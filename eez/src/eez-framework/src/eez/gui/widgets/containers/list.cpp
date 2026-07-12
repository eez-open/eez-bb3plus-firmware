/*
 * EEZ Modular Firmware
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

#if EEZ_OPTION_GUI

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// TODO remove: temporary touch scroll tracing
#define TOUCH_SCROLL_TRACE 0

#include <eez/core/os.h>

#include <eez/gui/gui.h>
#include <eez/gui/widgets/containers/list.h>

namespace eez {
namespace gui {

#define LIST_TYPE_VERTICAL 1
#define LIST_TYPE_HORIZONTAL 2

WidgetCursor g_findEnclosingScrollList;

static int getTouchScrollPixelOffset(const WidgetCursor &widgetCursor, int startPosition);

bool ListWidgetState::updateState() {
    WIDGET_STATE_START(ListWidget);

    auto newStartPosition = ytDataGetPosition(widgetCursor, widget->data);
    if ((int)newStartPosition != startPosition) {
        startPosition = newStartPosition;
        hasPreviousState = false;
    }
    auto newCount = eez::gui::count(widgetCursor, widget->data);
    if (newCount != count) {
        count = newCount;
        hasPreviousState = false;
    }

    touchScrollable = ytDataGetSize(widgetCursor, widget->data) > ytDataGetPageSize(widgetCursor, widget->data);

    auto newPixelOffset = getTouchScrollPixelOffset(widgetCursor, startPosition);
    if (newPixelOffset != pixelOffset) {
        pixelOffset = newPixelOffset;
        hasPreviousState = false;
    }

    WIDGET_STATE_END()
}

void ListWidgetState::enumChildren() {
    WidgetCursor &widgetCursor = g_widgetCursor;

    auto widget = (const ListWidget *)widgetCursor.widget;
    const Style *style = getStyle(widget->style);

    auto childWidget = static_cast<const Widget *>(widget->itemWidget);

    bool isVertical = widget->listType == LIST_TYPE_VERTICAL;

    bool isFindScrollList = g_findCallback && touchScrollable && widgetCursor.appContext->isTouchScrollEnabled(widgetCursor);
    WidgetCursor savedFindEnclosingScrollList;
    if (isFindScrollList) {
        savedFindEnclosingScrollList = g_findEnclosingScrollList;
        g_findEnclosingScrollList = widgetCursor;
        // widgetCursor.currentState already points to the first child
        g_findEnclosingScrollList.currentState = this;
    }

    auto savedX = widgetCursor.x;
    auto savedY = widgetCursor.y;
    auto savedW = widgetCursor.w;
    auto savedH = widgetCursor.h;

    auto savedCursor = widgetCursor.cursor;
    auto savedRefreshed = widgetCursor.refreshed;

    // While touch scrolling, items are moved by pixelOffset and clipped to the list.
    int renderPixelOffset = 0;
    bool clipped = false;
    Rect savedFindClipRect;
    if (!g_findCallback) {
        if (pixelOffset != 0 && display::beginClippedRendering(savedX, savedY, savedW, savedH)) {
            clipped = true;
            renderPixelOffset = pixelOffset;
        }

        if (clipped || renderedPixelOffset != 0) {
            // items moved since the previous frame, redraw everything
            drawRectangle(savedX, savedY, savedW, savedH, style, false, false, true);
            widgetCursor.refreshed = true;
        }

#if TOUCH_SCROLL_TRACE
        if (pixelOffset != 0 || renderedPixelOffset != 0) {
            printf("TS render t=%u start=%d count=%d pixelOffset=%d clipped=%d prevOffset=%d y=%d h=%d\n",
                (unsigned)millis(), startPosition, count, pixelOffset, clipped, renderedPixelOffset, savedY, savedH);
        }
#endif
        renderedPixelOffset = renderPixelOffset;
    } else {
        // forEachWidget walks the widget states of the last render,
        // so it must enumerate exactly the same items as the last render
        renderPixelOffset = renderedPixelOffset;
        clipped = renderedPixelOffset != 0;
        if (clipped) {
            // parts of the items outside of the list are not visible, so they can't be touched
            savedFindClipRect = g_findClipRect;
            g_findClipRect.x = savedX;
            g_findClipRect.y = savedY;
            g_findClipRect.w = savedW;
            g_findClipRect.h = savedH;
        }
    }

    widgetCursor.widget = childWidget;

    int extent = isVertical ? savedH : savedW;
    int itemExtent = isVertical ? childWidget->height : childWidget->width;
    int pitch = itemExtent + widget->gap;

    // When clipped, enumerate one item more, so that the number of
    // enumerated items doesn't change on every item boundary while scrolling.
    int limit = clipped ? extent + pitch : extent;

    int offset = -renderPixelOffset;

    Value oldValue;

    for (int index = startPosition; index >= 0 && index < count && offset < limit; ++index, offset += pitch) {
        if (offset + itemExtent <= 0) {
            // item is completely outside of the list
            continue;
        }

        int x = isVertical ? savedX : savedX + offset;
        int y = isVertical ? savedY + offset : savedY;

        if (clipped && !display::isInsideClippedRenderingArea(x, y, childWidget->width, childWidget->height)) {
            // item is (partially) outside of the display and too far to be drawn
            continue;
        }

        select(widgetCursor, widget->data, index, oldValue);

        widgetCursor.x = x;
        widgetCursor.y = y;
        widgetCursor.w = childWidget->width;
        widgetCursor.h = childWidget->height;

        widgetCursor.pushIterator(index);
        enumWidget();
        widgetCursor.popIterator();
    }

    deselect(widgetCursor, widget->data, oldValue);

    widgetCursor.widget = widget;

    widgetCursor.x = savedX;
    widgetCursor.y = savedY;
    widgetCursor.w = savedW;
    widgetCursor.h = savedH;

    widgetCursor.cursor = savedCursor;
    widgetCursor.refreshed = savedRefreshed;

    if (clipped) {
        if (!g_findCallback) {
            display::endClippedRendering();
        } else {
            g_findClipRect = savedFindClipRect;
        }
    }

    if (isFindScrollList) {
        g_findEnclosingScrollList = savedFindEnclosingScrollList;
    }
}

void ListWidgetState::render() {
    WidgetCursor &widgetCursor = g_widgetCursor;
    auto widget = (const ListWidget *)widgetCursor.widget;
    const Style *style = getStyle(widget->style);

    auto childWidget = static_cast<const Widget *>(widget->itemWidget);

    auto n = count - startPosition;

    if (widget->listType == LIST_TYPE_VERTICAL) {
        auto offset = n * childWidget->height + (n - 1) * widget->gap;
        auto height = widgetCursor.h;
        if (offset < height) {
            drawRectangle(widgetCursor.x, widgetCursor.y + offset, widgetCursor.w, MIN(widgetCursor.h, height - offset), style, false, false, true);
        }
    } else {
        auto offset = n * childWidget->width + (n - 1) * widget->gap;
        auto width = widgetCursor.w;
        if (offset < width) {
            drawRectangle(widgetCursor.x + offset, widgetCursor.y, MIN(widgetCursor.w, width - offset), widgetCursor.h, style, false, false, true);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Touch scrolling

// finger travel (px) along the list before the list takes over the touch
static const int TOUCH_SCROLL_DRAG_THRESHOLD = 12;

// After a flick the list travels velocity * TOUCH_SCROLL_FLING_DISTANCE_FACTOR (ms)
// before it stops (then it is moved to the nearest item).
static const float TOUCH_SCROLL_FLING_DISTANCE_FACTOR = 325.0f;

// After the finger is lifted the list moves to its rest position along an
// ease-out cubic curve, which ends with zero velocity at the given duration
// (unlike an exponential curve, it doesn't creep pixel by pixel at the end).
// Durations are in ms.
static const float TOUCH_SCROLL_MIN_FLING_DURATION = 300.0f;
static const float TOUCH_SCROLL_MAX_FLING_DURATION = 1200.0f;
static const float TOUCH_SCROLL_MIN_SETTLE_DURATION = 200.0f;
static const float TOUCH_SCROLL_MAX_SETTLE_DURATION = 400.0f;

// px/ms
static const float TOUCH_SCROLL_MIN_FLING_VELOCITY = 0.25f;
static const float TOUCH_SCROLL_MAX_FLING_VELOCITY = 8.0f;

// fling velocity is measured from the finger movement within this time before lift off
static const uint32_t TOUCH_SCROLL_VELOCITY_WINDOW_MS = 100;

// resistance when the list is pulled beyond its start or end
static const float TOUCH_SCROLL_RUBBER_BAND_COEFFICIENT = 0.55f;

static const int TOUCH_SCROLL_MAX_SAMPLES = 16;

enum TouchScrollPhase {
    TOUCH_SCROLL_IDLE,
    TOUCH_SCROLL_PENDING,   // finger is down, but hasn't moved far enough yet
    TOUCH_SCROLL_DRAGGING,
    TOUCH_SCROLL_ANIMATING  // finger is lifted, list is moving to its rest position
};

struct TouchScrollSample {
    uint32_t time;
    int position;
};

struct TouchScroll {
    TouchScrollPhase phase;

    WidgetCursor list;
    bool isVertical;
    int pitch;          // distance between two items in px
    int extent;         // list height (or width)
    int maxPosition;    // in items
    float maxScroll;    // in px

    float scroll;       // in px, outside of [0, maxScroll] while rubber banding
    int dataPosition;   // last position set to the list data

    int touchStart;
    int touchStartCross;
    float rawScrollStart;

    TouchScrollSample samples[TOUCH_SCROLL_MAX_SAMPLES];
    int numSamples;

    uint32_t animationStartTime;
    float animationStart;
    float animationTarget;
    float animationDuration;

    bool seen;          // list was rendered since the last tick
};

static TouchScroll g_touchScroll;

static int getAxisPosition(const Event &touchEvent) {
    return g_touchScroll.isVertical ? touchEvent.y : touchEvent.x;
}

static int getCrossAxisPosition(const Event &touchEvent) {
    return g_touchScroll.isVertical ? touchEvent.x : touchEvent.y;
}

static float rubberBand(float overscroll) {
    // the further it is pulled the harder it gets, never beyond extent
    float d = (float)g_touchScroll.extent;
    float c = TOUCH_SCROLL_RUBBER_BAND_COEFFICIENT;
    return d * c * overscroll / (c * overscroll + d);
}

static float rubberBandInverse(float overscroll) {
    float d = (float)g_touchScroll.extent;
    float c = TOUCH_SCROLL_RUBBER_BAND_COEFFICIENT;
    if (overscroll > 0.99f * d) {
        overscroll = 0.99f * d;
    }
    return d * overscroll / (c * (d - overscroll));
}

// raw scroll follows the finger, scroll is what is displayed
static float scrollFromRawScroll(float rawScroll) {
    if (rawScroll < 0) {
        return -rubberBand(-rawScroll);
    }
    if (rawScroll > g_touchScroll.maxScroll) {
        return g_touchScroll.maxScroll + rubberBand(rawScroll - g_touchScroll.maxScroll);
    }
    return rawScroll;
}

static float rawScrollFromScroll(float scroll) {
    if (scroll < 0) {
        return -rubberBandInverse(-scroll);
    }
    if (scroll > g_touchScroll.maxScroll) {
        return g_touchScroll.maxScroll + rubberBandInverse(scroll - g_touchScroll.maxScroll);
    }
    return scroll;
}

static void setTouchScroll(float scroll) {
    auto &ts = g_touchScroll;

    ts.scroll = scroll;

    int position = (int)floorf(scroll / ts.pitch);
    if (position < 0) {
        position = 0;
    } else if (position > ts.maxPosition) {
        position = ts.maxPosition;
    }

    if (position != ts.dataPosition) {
        ts.dataPosition = position;
        ytDataSetPosition(ts.list, ts.list.widget->data, position);
    }

#if TOUCH_SCROLL_TRACE
    printf("TS scroll t=%u phase=%d scroll=%.1f position=%d dataPosition=%d max=%d pitch=%d\n",
        (unsigned)millis(), (int)ts.phase, scroll, position,
        (int)ytDataGetPosition(ts.list, ts.list.widget->data), ts.maxPosition, ts.pitch);
#endif
}

static void stopTouchScroll() {
#if TOUCH_SCROLL_TRACE
    printf("TS stop t=%u phase=%d scroll=%.1f\n", (unsigned)millis(), (int)g_touchScroll.phase, g_touchScroll.scroll);
#endif
    g_touchScroll.phase = TOUCH_SCROLL_IDLE;
    g_touchScroll.list = WidgetCursor();
}

static void finishTouchScrollAnimation() {
    setTouchScroll(g_touchScroll.animationTarget);
    stopTouchScroll();
}

static void resetTouchScrollSamples() {
    g_touchScroll.numSamples = 0;
}

static void addTouchScrollSample(const Event &touchEvent) {
    auto &ts = g_touchScroll;
    if (ts.numSamples == TOUCH_SCROLL_MAX_SAMPLES) {
        for (int i = 1; i < TOUCH_SCROLL_MAX_SAMPLES; i++) {
            ts.samples[i - 1] = ts.samples[i];
        }
        ts.numSamples--;
    }
    ts.samples[ts.numSamples].time = touchEvent.time;
    ts.samples[ts.numSamples].position = getAxisPosition(touchEvent);
    ts.numSamples++;
}

// returns scroll velocity in px/ms
static float getTouchScrollVelocity(uint32_t liftOffTime) {
    auto &ts = g_touchScroll;

    if (ts.numSamples < 2) {
        return 0;
    }

    auto &last = ts.samples[ts.numSamples - 1];
    if (int32_t(liftOffTime - last.time) > (int32_t)TOUCH_SCROLL_VELOCITY_WINDOW_MS) {
        // finger was held still before lift off
        return 0;
    }

    int first = ts.numSamples - 1;
    while (first > 0 && int32_t(last.time - ts.samples[first - 1].time) <= (int32_t)TOUCH_SCROLL_VELOCITY_WINDOW_MS) {
        first--;
    }

    int32_t dt = int32_t(last.time - ts.samples[first].time);
    if (dt <= 0) {
        return 0;
    }

    // scroll moves in the opposite direction of the finger
    return -1.0f * (last.position - ts.samples[first].position) / dt;
}

static void startTouchScrollAnimation(float velocity) {
    auto &ts = g_touchScroll;

#if TOUCH_SCROLL_TRACE
    printf("TS release t=%u scroll=%.1f velocity=%.3f\n", (unsigned)millis(), ts.scroll, velocity);
#endif

    float destination = ts.scroll;

    bool isOverscrolled = ts.scroll < 0 || ts.scroll > ts.maxScroll;
    bool isFling = !isOverscrolled && fabsf(velocity) >= TOUCH_SCROLL_MIN_FLING_VELOCITY;
    if (isFling) {
        if (velocity > TOUCH_SCROLL_MAX_FLING_VELOCITY) {
            velocity = TOUCH_SCROLL_MAX_FLING_VELOCITY;
        } else if (velocity < -TOUCH_SCROLL_MAX_FLING_VELOCITY) {
            velocity = -TOUCH_SCROLL_MAX_FLING_VELOCITY;
        }
        destination += velocity * TOUCH_SCROLL_FLING_DISTANCE_FACTOR;
    }

    // rest position is aligned to an item
    float target = roundf(destination / ts.pitch) * ts.pitch;
    if (target < 0) {
        target = 0;
    } else if (target > ts.maxScroll) {
        target = ts.maxScroll;
    }

    float distance = target - ts.scroll;

    float duration;
    if (isFling && distance * velocity > 0) {
        // ease-out cubic starts with velocity 3 * distance / duration,
        // choose duration so that it continues with the finger velocity
        duration = 3.0f * distance / velocity;
        if (duration < TOUCH_SCROLL_MIN_FLING_DURATION) {
            duration = TOUCH_SCROLL_MIN_FLING_DURATION;
        } else if (duration > TOUCH_SCROLL_MAX_FLING_DURATION) {
            duration = TOUCH_SCROLL_MAX_FLING_DURATION;
        }
    } else {
        duration = TOUCH_SCROLL_MIN_SETTLE_DURATION + fabsf(distance);
        if (duration > TOUCH_SCROLL_MAX_SETTLE_DURATION) {
            duration = TOUCH_SCROLL_MAX_SETTLE_DURATION;
        }
    }

#if TOUCH_SCROLL_TRACE
    printf("TS target=%.1f duration=%.0f\n", target, duration);
#endif

    ts.animationStartTime = millis();
    ts.animationStart = ts.scroll;
    ts.animationTarget = target;
    ts.animationDuration = duration;
    ts.phase = TOUCH_SCROLL_ANIMATING;

    if (fabsf(distance) < 0.5f) {
        finishTouchScrollAnimation();
    }
}

static int getTouchScrollPixelOffset(const WidgetCursor &widgetCursor, int startPosition) {
    auto &ts = g_touchScroll;

    if (ts.phase == TOUCH_SCROLL_IDLE || widgetCursor != ts.list) {
        return 0;
    }

    ts.seen = true;

    if (ts.phase == TOUCH_SCROLL_PENDING) {
        // not yet known if this is a tap or a drag
        return 0;
    }

    int offset = (int)roundf(ts.scroll) - startPosition * ts.pitch;

    if (offset < -ts.extent) {
        offset = -ts.extent;
    } else if (offset > ts.extent + ts.pitch) {
        offset = ts.extent + ts.pitch;
    }

    return offset;
}

bool isTouchScrollableList(const WidgetCursor &widgetCursor) {
    if (widgetCursor.widget->type != WIDGET_TYPE_LIST || widgetCursor.currentState->type != WIDGET_TYPE_LIST) {
        return false;
    }
    auto listWidgetState = (ListWidgetState *)widgetCursor.currentState;
    return listWidgetState->touchScrollable && widgetCursor.appContext->isTouchScrollEnabled(widgetCursor);
}

bool touchScrollBegin(const WidgetCursor &listWidgetCursor, const Event &touchEvent) {
    auto &ts = g_touchScroll;

    bool caught = false;

    if (ts.phase == TOUCH_SCROLL_ANIMATING) {
        if (listWidgetCursor && listWidgetCursor == ts.list) {
            // finger stops the moving list and continues dragging it from there
            caught = true;
        } else {
            finishTouchScrollAnimation();
        }
    } else if (ts.phase != TOUCH_SCROLL_IDLE) {
        stopTouchScroll();
    }

    if (!caught) {
        if (!listWidgetCursor) {
            return false;
        }

        auto widget = (const ListWidget *)listWidgetCursor.widget;
        auto itemWidget = static_cast<const Widget *>(widget->itemWidget);

        ts.list = listWidgetCursor;
        ts.isVertical = widget->listType == LIST_TYPE_VERTICAL;
        ts.pitch = (ts.isVertical ? itemWidget->height : itemWidget->width) + widget->gap;
        ts.extent = ts.isVertical ? listWidgetCursor.h : listWidgetCursor.w;

        if (ts.pitch <= 0 || ts.extent <= 0) {
            stopTouchScroll();
            return false;
        }

        int size = ytDataGetSize(listWidgetCursor, widget->data);
        int pageSize = ytDataGetPageSize(listWidgetCursor, widget->data);
        ts.maxPosition = size > pageSize ? size - pageSize : 0;
        ts.maxScroll = 1.0f * ts.maxPosition * ts.pitch;

        ts.dataPosition = ytDataGetPosition(listWidgetCursor, widget->data);
        ts.scroll = 1.0f * MIN(ts.dataPosition, ts.maxPosition) * ts.pitch;
    }

    ts.touchStart = getAxisPosition(touchEvent);
    ts.touchStartCross = getCrossAxisPosition(touchEvent);
    ts.rawScrollStart = rawScrollFromScroll(ts.scroll);

    resetTouchScrollSamples();
    addTouchScrollSample(touchEvent);

    ts.phase = caught ? TOUCH_SCROLL_DRAGGING : TOUCH_SCROLL_PENDING;
    ts.seen = true;

    return caught;
}

bool touchScrollShouldCapture(const Event &touchEvent) {
    auto &ts = g_touchScroll;

    if (ts.phase != TOUCH_SCROLL_PENDING) {
        return false;
    }

    int distance = abs(getAxisPosition(touchEvent) - ts.touchStart);
    int crossDistance = abs(getCrossAxisPosition(touchEvent) - ts.touchStartCross);

    if (distance < TOUCH_SCROLL_DRAG_THRESHOLD) {
        if (crossDistance >= TOUCH_SCROLL_DRAG_THRESHOLD) {
            // finger moves across the list, leave it to the pressed widget
            stopTouchScroll();
        }
        return false;
    }

    if (crossDistance > distance) {
        stopTouchScroll();
        return false;
    }

    ts.phase = TOUCH_SCROLL_DRAGGING;

    // start dragging from here, so that the list doesn't jump by the threshold
    ts.touchStart = getAxisPosition(touchEvent);
    ts.rawScrollStart = rawScrollFromScroll(ts.scroll);

    resetTouchScrollSamples();
    addTouchScrollSample(touchEvent);

    return true;
}

void touchScrollOnTouch(const WidgetCursor &widgetCursor, Event &touchEvent) {
    auto &ts = g_touchScroll;

    if (ts.phase != TOUCH_SCROLL_DRAGGING) {
        return;
    }

    if (touchEvent.type == EVENT_TYPE_TOUCH_MOVE) {
        addTouchScrollSample(touchEvent);
        float rawScroll = ts.rawScrollStart + (ts.touchStart - getAxisPosition(touchEvent));
        setTouchScroll(scrollFromRawScroll(rawScroll));
    } else if (touchEvent.type == EVENT_TYPE_TOUCH_UP) {
        startTouchScrollAnimation(getTouchScrollVelocity(touchEvent.time));
    }
}

void touchScrollEnd() {
    if (g_touchScroll.phase == TOUCH_SCROLL_PENDING) {
        stopTouchScroll();
    }
}

const WidgetCursor &getTouchScrollList() {
    return g_touchScroll.list;
}

void touchScrollTick() {
    auto &ts = g_touchScroll;

    if (ts.phase == TOUCH_SCROLL_IDLE) {
        return;
    }

    if (!ts.seen) {
        // list is not displayed anymore
        stopTouchScroll();
        return;
    }
    ts.seen = false;

    if (ts.phase == TOUCH_SCROLL_ANIMATING) {
        float t = (float)(uint32_t)(millis() - ts.animationStartTime) / ts.animationDuration;
        if (t >= 1.0f) {
            finishTouchScrollAnimation();
        } else {
            float k = 1.0f - t;
            setTouchScroll(ts.animationTarget - (ts.animationTarget - ts.animationStart) * k * k * k);
        }
    }
}

} // namespace gui
} // namespace eez

#endif // EEZ_OPTION_GUI
