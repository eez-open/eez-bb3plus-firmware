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
        context: null,
        imageData: null
    },

    // Draws the frame (width x height pixels, RGBA) on the canvas of the page
    // (Module.canvas). Called on the main thread of the page.
    bb3_web_page_put_frame__deps: ["$bb3WebPage"],
    bb3_web_page_put_frame: function (frame, width, height) {
        var canvas = Module["canvas"];
        if (!canvas) {
            return;
        }

        var imageData = bb3WebPage.imageData;
        if (!imageData || imageData.width != width || imageData.height != height) {
            canvas.width = width;
            canvas.height = height;
            // the alpha of the frame is not used
            bb3WebPage.context = canvas.getContext("2d", { alpha: false });
            imageData = bb3WebPage.imageData = bb3WebPage.context.createImageData(width, height);
        }

        // a copy: the memory of BB3+ is shared between the threads
        imageData.data.set(HEAPU8.subarray(frame, frame + width * height * 4));
        bb3WebPage.context.putImageData(imageData, 0, 0);
    }
});
