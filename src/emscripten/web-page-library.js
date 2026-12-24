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

// The JavaScript functions of web-page.cpp (Emscripten JS library)

addToLibrary({
    $bb3WebPage: {
        pixels: null
    },

    // Gives the frame (width x height pixels, RGBA) to the page:
    // Module.onDisplayFrame(pixels, width, height), the pixels are valid until the
    // next one. Called on the main thread of the page.
    bb3_web_page_put_frame__deps: ["$bb3WebPage"],
    bb3_web_page_put_frame: function (frame, width, height) {
        if (!Module["onDisplayFrame"]) {
            return;
        }

        var size = width * height * 4;
        if (!bb3WebPage.pixels || bb3WebPage.pixels.length != size) {
            bb3WebPage.pixels = new Uint8Array(size);
        }

        // a copy: the memory of BB3+ is shared between the threads
        bb3WebPage.pixels.set(HEAPU8.subarray(frame, frame + size));
        Module["onDisplayFrame"](bb3WebPage.pixels, width, height);
    }
});
