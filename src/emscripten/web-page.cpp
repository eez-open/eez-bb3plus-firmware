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

// The functions the web page (web/main.js) calls, on the main thread of the
// page. BB3+ runs in its own threads, so they only pass the data on and
// return.

#include <eez/conf-internal.h>

#include <emscripten.h>

#include <eez/core/os.h>
#include <eez/gui/gui.h>
#include <eez/gui/display.h>

#include <bb3/console.h>
#include <bb3/firmware.h>
#include <bb3/keyboard.h>

extern "C" {

// web-page-library.js: draws the frame on the canvas of the page
void bb3_web_page_put_frame(const uint32_t *frame, int width, int height);

////////////////////////////////////////////////////////////////////////////////
// The display

EMSCRIPTEN_KEEPALIVE int bb3_web_page_get_display_width() {
    return DISPLAY_WIDTH;
}

EMSCRIPTEN_KEEPALIVE int bb3_web_page_get_display_height() {
    return DISPLAY_HEIGHT;
}

// Called for every frame of the page (requestAnimationFrame): draws the frame
// of the display if there is a new one. Returns 1 if it is drawn.
EMSCRIPTEN_KEEPALIVE int bb3_web_page_draw_frame() {
    static uint32_t g_drawnFrameCounter;

    uint32_t counter;
    const uint32_t *frame = eez::gui::display::getPresentedFrame(counter);
    if (!frame || counter == g_drawnFrameCounter) {
        return 0;
    }
    g_drawnFrameCounter = counter;

    bb3_web_page_put_frame(frame, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    return 1;
}

////////////////////////////////////////////////////////////////////////////////
// The keyboard. The mouse and the mouse wheel (the encoder) are onPointerEvent
// and onMouseWheelEvent of the EEZ Framework.

// mod: KEY_MOD_..., scancode: the USB HID usage of the key (KEY_...)
EMSCRIPTEN_KEEPALIVE void bb3_web_page_on_key_down(int mod, int scancode) {
    eez::keyboard::onKeyPressed((uint8_t)mod, (uint8_t)scancode);
}

////////////////////////////////////////////////////////////////////////////////
// The console: the serial SCPI interface, as stdin of the other simulators.
// Its output is stdout (print of the page).

EMSCRIPTEN_KEEPALIVE void bb3_web_page_console_input(const char *text) {
    for (; *text; text++) {
        eez::console::put(*text);
    }
}

////////////////////////////////////////////////////////////////////////////////

// 1 when BB3+ has booted
EMSCRIPTEN_KEEPALIVE int bb3_web_page_is_booted() {
    return eez::g_isBooted;
}

} // extern "C"
