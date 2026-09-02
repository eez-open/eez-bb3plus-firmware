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

#include <eez/gui/gui.h>
#include <eez/gui/thread.h>

#include <bb3/keyboard.h>
#include <bb3/mouse.h>
#include <bb3/system.h>
#include <bb3/usb.h>

#include <bb3/gui/document.h>

using namespace eez::gui;
using namespace eez::gui::display;

namespace eez {
namespace mouse {

static bool g_mouseCursorVisible;
MouseInfo g_mouseInfo;

static Event g_lastEvent;

static WidgetCursor g_foundWidgetAtMouse;

static bool g_lastMouseCursorVisible;
static int g_lastMouseCursorX;
static int g_lastMouseCursorY;

void onMouseEvent() {
    g_mouseCursorVisible = true;

    auto pressed = g_mouseInfo.button1 || g_mouseInfo.button2 || g_mouseInfo.button3;
    int x = g_mouseInfo.x;
    int y = g_mouseInfo.y;

    onTouchEvent(pressed, x, y, g_lastEvent);
}

bool isDisplayDirty() {
    if (
        g_lastMouseCursorVisible != g_mouseCursorVisible ||
        g_lastMouseCursorX != g_mouseInfo.x ||
        g_lastMouseCursorY != g_mouseInfo.y
    ) {
    	g_lastMouseCursorVisible = g_mouseCursorVisible;
    	g_lastMouseCursorX = g_mouseInfo.x;
    	g_lastMouseCursorY = g_mouseInfo.y;

        auto foundWidgetAtMouse = findWidget(g_mouseInfo.x, g_mouseInfo.y, false);
        if (getWidgetTouchFunction(foundWidgetAtMouse)) {
            g_foundWidgetAtMouse = foundWidgetAtMouse;
        } else {
            g_foundWidgetAtMouse = 0;
        }

    	return true;
    }

    return false;
}

void updateDisplay() {
    using namespace gui;

    if (g_lastMouseCursorVisible) {
        if (g_lastMouseCursorX < getDisplayWidth() && g_lastMouseCursorY < getDisplayHeight()) {
            auto bitmap = getBitmap(BITMAP_ID_MOUSE_CURSOR);

            Image image;

            image.width = bitmap->w;
            image.height = bitmap->h;
            image.bpp = bitmap->bpp;
            image.lineOffset = 0;
            image.pixels = (uint8_t *)bitmap->pixels;

            if (g_lastMouseCursorX + (int)image.width > getDisplayWidth()) {
                image.width = getDisplayWidth() - g_lastMouseCursorX;
                image.lineOffset = bitmap->w - image.width;
            }

            if (g_lastMouseCursorY + (int)image.height > getDisplayHeight()) {
                image.height = getDisplayHeight() - g_lastMouseCursorY;
            }

            if (g_foundWidgetAtMouse) {
                int16_t w;
                int16_t h;

                auto overlay = getOverlay(g_foundWidgetAtMouse);
                if (overlay && overlay->widgetOverrides) {
                    w = overlay->width;
                    h = overlay->height;
                } else {
                    w = g_foundWidgetAtMouse.w;
                    h = g_foundWidgetAtMouse.h;
                }

                drawFocusFrame(g_foundWidgetAtMouse.x, g_foundWidgetAtMouse.y, w, h);
            }

            display::drawBitmap(&image, g_lastMouseCursorX, g_lastMouseCursorY);
        }
    }
}

void onPageChanged() {
    g_foundWidgetAtMouse = 0;
}

void onMouseDisconnected() {
    g_mouseCursorVisible = false;

	g_lastEvent.type = EVENT_TYPE_TOUCH_NONE;
	g_lastEvent.x = -1;
	g_lastEvent.y = -1;
}

void onMouseEvent(bool mouseButton1IsPressed, int mouseX, int mouseY) {
    g_mouseInfo.x = mouseX;
    g_mouseInfo.y = mouseY;
    g_mouseInfo.button1 = mouseButton1IsPressed;
    g_mouseInfo.button2 = 0;
    g_mouseInfo.button3 = 0;

    onMouseEvent();
}

bool isMouseEnabled() {
    using namespace eez::usb;
    return g_usbMode == USB_MODE_HOST || g_usbMode == USB_MODE_OTG;
}

} // mouse
} // eez
