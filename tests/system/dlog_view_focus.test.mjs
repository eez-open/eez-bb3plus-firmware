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

// The data log view: every field the encoder changes is drawn focused, in the
// fill of the focused state style, as on the other pages. Before, the X axis
// Offset and Div of the page bar (a Container with the action around a label
// and a value) were drawn as if not focused, the cursor of the graph showed
// its x value with the colors swapped, and the Offset and Div of the floating
// legend (a Container with the action around the value) were drawn as if not
// focused.
//
// The focus color is read from the Y Offset of the docked legend, the first
// field (it has the focus when the view opens), so the test doesn't depend on
// the theme. The display is read over the push port.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { PAGE, openMainMenu, touch, waitForNoToast, waitForPage } from "../lib/gui.mjs";
import { PushClient, stableDisplayImage } from "../lib/push.mjs";

// display coordinates of a pixel inside a field, off its text: the docked
// legend (Y Offset, Y Div, Cursor), the page bar (X axis Offset and Div), the
// floating legend (Offset and Div of U)
const Y_OFFSET = [230, 50];
const Y_DIV = [437, 50];
const CURSOR_VALUE = [795, 50];
const X_OFFSET = [75, 470];
const X_DIV = [208, 470];
const U_OFFSET = [140, 100];
const U_DIV = [265, 100];
// rows of the graph: one the cursor line crosses, one through the box of the
// x value of the cursor at the bottom
const GRAPH_ROW = 200;
const CURSOR_BOX_ROW = 420;

// the drawer: its button in the page bar (also the close button of the
// drawer), the settings tab, the Legend dropdown and its Float option
const DRAWER = [765, 452];
const DRAWER_SETTINGS = [698, 25];
const LEGEND = [708, 104];
const LEGEND_FLOAT = [698, 226];

const RECORDING = "/Recordings/focus.dlog";

const at = (image, [x, y]) => image.pixel(x, y);

// the number of pixels of the row in the color
function countInRow(image, y, color) {
    let count = 0;
    for (let x = 0; x < image.width; x++) {
        if (image.pixel(x, y) === color) {
            count++;
        }
    }
    return count;
}

// each channel of the colors (0xRRGGBB) at most tolerance apart
function near(a, b, tolerance) {
    return [16, 8, 0].every(shift => Math.abs(((a >> shift) & 0xff) - ((b >> shift) & 0xff)) <= tolerance);
}

const hex = color => "#" + color.toString(16).padStart(6, "0");

// the focus moves to the next field, then the toast of its encoder step closes
async function press(bb3) {
    await bb3.write("SIMU:ENC 0,ON");
    await sleep(400);
    await waitForNoToast(bb3);
}

test("data log view: the focused fields are filled with the focus color", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    // the GUI started (a recording started before shows the main page)
    await openMainMenu(bb3);
    await bb3.write('SENS:DLOG:ITEM1 "U",(@101)');
    await bb3.write('SENS:DLOG:ITEM2 "I",(@101)');
    await bb3.write(`INIT:DLOG "${RECORDING}"`);
    await sleep(2000);
    await bb3.write("ABOR:DLOG");

    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    await push.command("SUBS:DISP 30");
    await bb3.write(`DISP:DLOG "${RECORDING}"`);
    await waitForPage(bb3, page => page === PAGE.DLOG_VIEW, "the data log view");

    // loaded (not "Loading..."): the focused Y Offset differs from the Cursor
    // field next to it
    let image;
    for (let i = 0; ; i++) {
        image = await stableDisplayImage(push);
        if (at(image, Y_OFFSET) !== at(image, CURSOR_VALUE)) {
            break;
        }
        assert.ok(i < 20, "the data log view isn't loaded");
        await sleep(250);
    }
    const focus = at(image, Y_OFFSET);
    const field = at(image, X_OFFSET);
    assert.notEqual(field, focus);
    assert.notEqual(at(image, Y_DIV), focus);
    assert.equal(at(image, X_DIV), field);
    assert.equal(countInRow(image, GRAPH_ROW, focus), 0);

    // Y Div, then the cursor: its line and the box of its x value
    await press(bb3);
    await press(bb3);
    image = await stableDisplayImage(push);
    assert.notEqual(at(image, Y_OFFSET), focus);
    assert.notEqual(at(image, Y_DIV), focus);
    assert.equal(countInRow(image, GRAPH_ROW, focus), 1, "the cursor line");
    const boxPixels = countInRow(image, CURSOR_BOX_ROW, focus);
    assert.ok(boxPixels >= 40, `the box of the x value of the cursor: ${boxPixels} px in the focus color`);

    // the X axis Offset, then Div
    await press(bb3);
    image = await stableDisplayImage(push);
    assert.equal(countInRow(image, GRAPH_ROW, focus), 0);
    assert.equal(at(image, X_OFFSET), focus);
    assert.equal(at(image, X_DIV), field);
    await press(bb3);
    image = await stableDisplayImage(push);
    assert.equal(at(image, X_OFFSET), field);
    assert.equal(at(image, X_DIV), focus);

    // the floating legend: the presses come to the Offset of U, then to its
    // Div, filled with the focus color (in the opacity of the legend)
    for (const point of [DRAWER, DRAWER_SETTINGS, LEGEND, LEGEND_FLOAT, DRAWER]) {
        await touch(bb3, point);
    }
    image = await stableDisplayImage(push);
    const uOffset = at(image, U_OFFSET);
    const uDiv = at(image, U_DIV);
    assert.ok(!near(uOffset, focus, 60), `the Offset of U before the focus: ${hex(uOffset)}`);
    for (let i = 0; at(image, U_OFFSET) === uOffset; i++) {
        assert.ok(i < 8, "the Offset of U doesn't get the focus");
        await press(bb3);
        image = await stableDisplayImage(push);
    }
    assert.ok(near(at(image, U_OFFSET), focus, 60), `the focused Offset of U: ${hex(at(image, U_OFFSET))}, focus ${hex(focus)}`);
    assert.equal(at(image, U_DIV), uDiv);
    await press(bb3);
    image = await stableDisplayImage(push);
    assert.equal(at(image, U_OFFSET), uOffset);
    assert.ok(near(at(image, U_DIV), focus, 60), `the focused Div of U: ${hex(at(image, U_DIV))}, focus ${hex(focus)}`);

    push.close();
    assert.deepEqual(await bb3.errors(), []);
});
