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

#include <memory.h>
#include <string.h>
#include <stdio.h>

#include <eez/gui/gui.h>

#include <bb3/keyboard.h>
#include <bb3/firmware.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/screenshot.h>

#include <bb3/gui/document.h>

using namespace eez::gui;

namespace eez {
namespace keyboard {

static WidgetCursor g_focusWidgetCursor;
static WidgetCursor g_lastFocusWidgetCursor;

KeyboardInfo g_keyboardInfo;

static void moveToNextFocusCursor();
static void moveToPreviousFocusCursor();

////////////////////////////////////////////////////////////////////////////////

bool isDisplayDirty() {
    if (g_lastFocusWidgetCursor != g_focusWidgetCursor) {
        g_lastFocusWidgetCursor = g_focusWidgetCursor;
    	return true;
    }

    return false;
}

void updateDisplay() {
    using namespace gui;

    if (g_lastFocusWidgetCursor) {
        display::drawFocusFrame(
            g_lastFocusWidgetCursor.x, g_lastFocusWidgetCursor.y, 
            g_lastFocusWidgetCursor.w, g_lastFocusWidgetCursor.h
        );
    }
}

void onPageChanged() {
    g_focusWidgetCursor = 0;
}

void onKeyDown(uint16_t param) {
    if (getActivePageId() != PAGE_ID_SYS_SETTINGS_USB) {
        uint8_t key = param & 0xFF;
        uint8_t mod = param >> 8;

        bool handled = false;

        if (g_focusWidgetCursor) {
            handled = g_focusWidgetCursor.currentState->onKeyboard(g_focusWidgetCursor, key, mod);
        }

        if (!handled) {
            if (mod == 0) {
                if (key == KEY_TAB) {
                    moveToNextFocusCursor();
                } else if (key == KEY_PRINTSCREEN) {
                    takeScreenshot();
                } else {
                    if (key == KEY_HOME) {
                        goBack();
                    } else if (key == KEY_ESCAPE) {
                        popPage();
                    } else if (key == KEY_SPACEBAR || key == KEY_ENTER) {
                        if (g_focusWidgetCursor) {
                            auto action = getWidgetAction(g_focusWidgetCursor);
                            if (action) {
                                setFoundWidgetAtDown(g_focusWidgetCursor);
                                executeAction(g_focusWidgetCursor, action);
                            }
                        }
                    }
                }
            } else if (mod == KEY_MOD_LSHIFT || mod == KEY_MOD_RSHIFT) {
                if (key == KEY_TAB) {
                    moveToPreviousFocusCursor();
                }
            }
        }
    }    
}

void onKeyPressed(uint8_t mod, uint8_t scancode) {
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_KEY_DOWN, (mod << 8) | scancode);

    g_keyboardInfo.state = 0;

    g_keyboardInfo.lctrl = mod & KEY_MOD_LCTRL ? 1 : 0;
    g_keyboardInfo.lshift = mod & KEY_MOD_LSHIFT ? 1 : 0;
    g_keyboardInfo.lalt = mod & KEY_MOD_LALT ? 1 : 0;
    g_keyboardInfo.lgui = 0;

    g_keyboardInfo.rctrl = mod & KEY_MOD_RCTRL ? 1 : 0;
    g_keyboardInfo.rshift = mod & KEY_MOD_RSHIFT ? 1 : 0;
    g_keyboardInfo.ralt = mod & KEY_MOD_RALT ? 1 : 0;
    g_keyboardInfo.rgui = 0;

    g_keyboardInfo.keys[0] = scancode;
}

#if !defined(__EMSCRIPTEN__)
void onKeyboardEvent(SDL_KeyboardEvent *key) {
    uint8_t mod = 
        (key->keysym.mod & KMOD_LCTRL ? KEY_MOD_LCTRL : 0) |
        (key->keysym.mod & KMOD_LSHIFT ? KEY_MOD_LSHIFT : 0) |
        (key->keysym.mod & KMOD_LALT ? KEY_MOD_LALT : 0) |
        (key->keysym.mod & KMOD_RCTRL ? KEY_MOD_RCTRL : 0) |
        (key->keysym.mod & KMOD_RSHIFT ? KEY_MOD_RSHIFT : 0) |
        (key->keysym.mod & KMOD_RALT ? KEY_MOD_RALT : 0);

    onKeyPressed(mod, key->keysym.scancode);
}
#endif

////////////////////////////////////////////////////////////////////////////////

static int g_findFocusCursorState;
static WidgetCursor g_focusWidgetCursorIter;

static bool isKeyboardEnabledForWidget(const WidgetCursor& widgetCursor) {
	Overlay *overlay = getOverlay(widgetCursor);
    if (overlay && !overlay->state) {
        return false;
    }

    auto action = getWidgetAction(widgetCursor);
    if (action != ACTION_ID_NONE) {
        return true;
    }

    if (widgetCursor.currentState->hasOnKeyboard()) {
        return true;
    }

    return false;
}

static void findNextFocusCursor() {
    const WidgetCursor& widgetCursor = g_widgetCursor;

    if (isKeyboardEnabledForWidget(widgetCursor)) {
        if (g_findFocusCursorState == 0) {
            g_focusWidgetCursorIter = widgetCursor;
            g_findFocusCursorState = 1;
        }

        if (g_findFocusCursorState == 1) {
            if (g_focusWidgetCursor == widgetCursor) {
                g_findFocusCursorState = 2;
            }
        } else if (g_findFocusCursorState == 2) {
            g_focusWidgetCursorIter = widgetCursor;
            g_findFocusCursorState = 3;
        }
    }
}

static void moveToNextFocusCursor() {
    g_findFocusCursorState = 0;
    g_focusWidgetCursorIter = 0;
    
    forEachWidget(findNextFocusCursor);
    
    if (g_findFocusCursorState > 0) {
        g_focusWidgetCursor = g_focusWidgetCursorIter;
    } else {
        g_focusWidgetCursor = 0;
    }
}

static void findPreviousFocusCursor() {
    const WidgetCursor& widgetCursor = g_widgetCursor;

    if (isKeyboardEnabledForWidget(widgetCursor)) {
        if (g_findFocusCursorState == 0) {
            g_focusWidgetCursorIter = widgetCursor;
            g_findFocusCursorState = 1;
        } else if (g_findFocusCursorState == 1) {
            if (g_focusWidgetCursor == widgetCursor) {
                g_findFocusCursorState = 2;
            } else {
                g_focusWidgetCursorIter = widgetCursor;
            }
        }
    }
}

static void moveToPreviousFocusCursor() {
    g_findFocusCursorState = 0;
    g_focusWidgetCursorIter = 0;

    forEachWidget(findPreviousFocusCursor);
    
    if (g_findFocusCursorState > 0) {
        g_focusWidgetCursor = g_focusWidgetCursorIter;
    } else {
        g_focusWidgetCursor = 0;
    }
}

////////////////////////////////////////////////////////////////////////////////

} // keyboard
} // eez
