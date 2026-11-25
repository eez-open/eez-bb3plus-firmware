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

// The display over the push port (SUBScribe:DISPlay, FRAME_DISPLAY): the first
// frame is all of the display (800 x 480, in the simulator without the front
// panel around it), then the rectangles that changed, as QOI images or raw
// pixels. A client that copies the rectangles into its image has the frame
// BB3+ shows, also when it reads slowly and BB3+ skips frames. The text
// message (DISPlay:TEXT) changes the display.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { waitForGui } from "../lib/gui.mjs";
import { DISPLAY_ENCODING_QOI, DISPLAY_FLAG_ON, DisplayImage, PushClient } from "../lib/push.mjs";

const options = { simOnly: true };

const WIDTH = 800;
const HEIGHT = 480;

const SCPI_ERROR_DATA_OUT_OF_RANGE = -222;
const SCPI_ERROR_PUSH_PORT_ONLY = 773;

const connect = bb3 => PushClient.connect(bb3.host, bb3.sim.pushPort);

// the display frames of the client from the frame index on, at least one
async function waitForDisplayFrames(push, from = 0, timeout = 5000) {
    for (const start = Date.now(); Date.now() - start < timeout; ) {
        const frames = push.displayFrames(from);
        if (frames.length > 0) {
            return frames;
        }
        await sleep(20);
    }
    assert.fail("no display frame");
}

// Waits until the display doesn't change for quiet ms: the start of the
// simulator and the opening of a page are animations of whole frames.
async function waitForIdleDisplay(push, quiet = 500, timeout = 10000) {
    let count = push.displayFrames().length;
    let changedAt = Date.now();
    for (const start = Date.now(); Date.now() - start < timeout; ) {
        await sleep(50);
        const newCount = push.displayFrames().length;
        if (newCount !== count) {
            count = newCount;
            changedAt = Date.now();
        } else if (Date.now() - changedAt >= quiet) {
            return;
        }
    }
    assert.fail("the display keeps changing");
}

// the image of the display from all the display frames of the client
function imageOf(push) {
    const image = new DisplayImage();
    for (const frame of push.displayFrames()) {
        image.apply(frame);
    }
    return image;
}

const areaOf = frame => frame.rects.reduce((area, rect) => area + rect.w * rect.h, 0);

// every pixel of the display is in exactly one rectangle
function assertAllOfTheDisplay(frame) {
    const covered = new Uint8Array(frame.width * frame.height);
    for (const rect of frame.rects) {
        assert.ok(rect.x + rect.w <= frame.width && rect.y + rect.h <= frame.height, `rectangle ${JSON.stringify(rect)} outside`);
        for (let y = rect.y; y < rect.y + rect.h; y++) {
            for (let x = rect.x; x < rect.x + rect.w; x++) {
                covered[y * frame.width + x]++;
            }
        }
    }
    assert.ok(covered.every(count => count === 1), "the rectangles don't cover the display exactly once");
}

// Changes the text message every interval ms for duration ms.
async function changeText(bb3, duration, interval) {
    for (let i = 0, start = Date.now(); Date.now() - start < duration; i++) {
        await bb3.write(`DISP:TEXT "Text ${i}"`);
        await sleep(interval);
    }
}

test("push display: the first frame is all of the display", options, async bb3 => {
    const push = await connect(bb3);
    try {
        assert.deepEqual(await push.command("SUBS:DISP 30"), []);
        const from = push.frames.length;
        await push.command("SUBS:DISP?");
        assert.deepEqual(push.outputs(from), ["30"]);

        const [frame] = await waitForDisplayFrames(push);
        assert.equal(frame.width, WIDTH);
        assert.equal(frame.height, HEIGHT);
        assert.ok(frame.frame > 0);
        assert.equal(frame.flags & DISPLAY_FLAG_ON, DISPLAY_FLAG_ON);
        assertAllOfTheDisplay(frame);
        // QOI: the GUI is mostly flat colors
        assert.ok(frame.rects.some(rect => rect.encoding === DISPLAY_ENCODING_QOI), "no QOI rectangle");
        assert.ok(frame.size < (WIDTH * HEIGHT * 3) / 10, `${frame.size} bytes`);

        // the main page, not an empty frame
        const image = imageOf(push);
        const colors = new Set();
        for (let i = 0; i < image.pixels.length; i += 3) {
            colors.add(image.pixels.readUIntBE(i, 3));
        }
        assert.ok(colors.size > 10, `${colors.size} colors`);
    } finally {
        push.close();
    }
});

test("push display: a change sends only the rectangles that changed", options, async bb3 => {
    const push = await connect(bb3);
    try {
        await push.command("SUBS:DISP 30");
        await waitForDisplayFrames(push);
        // the text message page opens after the start of the GUI
        await waitForGui(bb3);
        await bb3.write('DISP:TEXT "Hello"');
        await waitForIdleDisplay(push);

        const from = push.frames.length;
        await bb3.write('DISP:TEXT "World"');
        const frames = await waitForDisplayFrames(push, from);
        await sleep(500);
        const area = push.displayFrames(from).reduce((sum, frame) => sum + areaOf(frame), 0);
        assert.ok(area > 0, "nothing changed");
        assert.ok(area < (WIDTH * HEIGHT) / 4, `${area} pixels sent for a new text`);
        assert.ok(frames[0].rects.every(rect => rect.x % 16 === 0 && rect.y % 16 === 0), "rectangles of whole tiles");
    } finally {
        push.close();
    }
});

test("push display: the image of a client is the frame BB3+ shows, also after reading slowly", options, async bb3 => {
    const slow = await connect(bb3);
    const late = await connect(bb3);
    try {
        await slow.command("SUBS:DISP 60");
        await waitForDisplayFrames(slow);
        // the text message page opens after the start of the GUI: both are
        // animations of whole frames
        await waitForGui(bb3);
        await bb3.write('DISP:TEXT "The first text"');
        await waitForIdleDisplay(slow);

        // BB3+ skips frames while the client doesn't read
        slow.socket.pause();
        await changeText(bb3, 1500, 30);
        slow.socket.resume();
        await bb3.write('DISP:TEXT "The last text"');

        // a client that subscribes now gets all of the display in one frame
        await late.command("SUBS:DISP 60");
        await waitForDisplayFrames(late);

        let slowImage;
        let lateImage;
        for (const start = Date.now(); Date.now() - start < 5000; ) {
            await sleep(100);
            slowImage = imageOf(slow);
            lateImage = imageOf(late);
            if (slowImage.frame === lateImage.frame) {
                break;
            }
        }
        assert.equal(slowImage.frame, lateImage.frame, "the clients never got the same frame");
        assert.ok(slowImage.pixels.equals(lateImage.pixels), "the images of the same frame differ");

        const frames = slow.displayFrames();
        assert.ok(frames.length > 2, `${frames.length} frames`);
        assert.ok(frames.slice(1).some(frame => areaOf(frame) < WIDTH * HEIGHT), "every frame sent all of the display");
        for (let i = 1; i < frames.length; i++) {
            assert.ok(frames[i].frame > frames[i - 1].frame, "the frame numbers grow");
        }
    } finally {
        slow.close();
        late.close();
    }
});

test("push display: at most fps frames per second", options, async bb3 => {
    const slow = await connect(bb3);
    const fast = await connect(bb3);
    try {
        await slow.command("SUBS:DISP 2");
        await fast.command("SUBS:DISP 30");
        await waitForDisplayFrames(slow);
        await waitForDisplayFrames(fast);
        await sleep(600);

        const slowFrom = slow.frames.length;
        const fastFrom = fast.frames.length;
        await changeText(bb3, 2000, 40);
        const slowCount = slow.displayFrames(slowFrom).length;
        const fastCount = fast.displayFrames(fastFrom).length;
        assert.ok(slowCount >= 2 && slowCount <= 5, `${slowCount} frames at 2 fps in 2 s`);
        assert.ok(fastCount >= 10, `${fastCount} frames at 30 fps in 2 s`);
    } finally {
        slow.close();
        fast.close();
    }
});

test("push display: the subscription ends with 0 and SUBS:CLE, only on the push port", options, async bb3 => {
    const push = await connect(bb3);
    try {
        await push.command("SUBS:DISP 30");
        await waitForDisplayFrames(push);

        // no frames without the subscription
        await push.command("SUBS:DISP 0");
        await sleep(200);
        let from = push.frames.length;
        await changeText(bb3, 500, 50);
        assert.equal(push.displayFrames(from).length, 0);

        // a new subscription starts with all of the display
        from = push.frames.length;
        await push.command("SUBS:DISP 10");
        const [frame] = await waitForDisplayFrames(push, from);
        assertAllOfTheDisplay(frame);

        await push.command("SUBS:CLE");
        from = push.frames.length;
        await push.command("SUBS:DISP?");
        assert.deepEqual(push.outputs(from), ["0"]);

        assert.deepEqual(await push.command("SUBS:DISP 61"), [SCPI_ERROR_DATA_OUT_OF_RANGE]);
        assert.deepEqual(await push.command("SUBS:DISP -1"), [SCPI_ERROR_DATA_OUT_OF_RANGE]);

        await bb3.expectError("SUBS:DISP 10", SCPI_ERROR_PUSH_PORT_ONLY);
        await bb3.expectError("SUBS:DISP?", SCPI_ERROR_PUSH_PORT_ONLY);
    } finally {
        push.close();
    }
});
