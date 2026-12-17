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

// The brightness of the display backlight in percent: DISPlay:BRIGhtness and
// the Backlight slider of the display settings (page sys_settings_display).

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { DISPLAY_X, DISPLAY_Y, MENU_SETTINGS, PAGE, openMainMenu, touch, waitForPage } from "../lib/gui.mjs";

// display coordinates: the Display tile of the settings page
const SETTINGS_DISPLAY = [302, 161];
// the slider of the Backlight row (the first row of the first group): the knob
// at 0 and at 100
const SLIDER_Y = 71;
const SLIDER_MIN_X = 249;
const SLIDER_MAX_X = 678;

async function drag(bb3, x1, x2) {
    await bb3.write(`SIMU:TOUCH ${x1 + DISPLAY_X},${SLIDER_Y + DISPLAY_Y},${x2 + DISPLAY_X},${SLIDER_Y + DISPLAY_Y},300`);
    await sleep(1000);
}

test("DISPlay:BRIGhtness takes 0 to 100 percent", async bb3 => {
    const saved = await bb3.queryInt("DISP:BRIG?");

    await bb3.write("DISP:BRIG 0");
    assert.equal(await bb3.queryInt("DISP:BRIG?"), 0);
    await bb3.write("DISP:BRIG 100");
    assert.equal(await bb3.queryInt("DISP:BRIG?"), 100);
    assert.deepEqual(await bb3.errors(), []);

    await bb3.expectError("DISP:BRIG 101", -222);
    assert.equal(await bb3.queryInt("DISP:BRIG?"), 100);

    await bb3.write(`DISP:BRIG ${saved}`);
    assert.deepEqual(await bb3.errors(), []);
});

test("the Backlight slider of the display settings sets the brightness", { simOnly: true }, async bb3 => {
    await bb3.write("DISP:BRIG 0");

    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS, "the settings");
    await touch(bb3, SETTINGS_DISPLAY);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_DISPLAY, "the display settings");

    // the knob to the end and to the middle
    await drag(bb3, SLIDER_MIN_X, SLIDER_MAX_X + 40);
    assert.equal(await bb3.queryInt("DISP:BRIG?"), 100);

    await drag(bb3, SLIDER_MAX_X, (SLIDER_MIN_X + SLIDER_MAX_X) / 2);
    const middle = await bb3.queryInt("DISP:BRIG?");
    assert.ok(Math.abs(middle - 50) <= 2, `the brightness in the middle is ${middle}`);

    // SCPI moves the knob: a drag from the knob at 25 % to the start
    await bb3.write("DISP:BRIG 25");
    await sleep(200);
    await drag(bb3, SLIDER_MIN_X + (SLIDER_MAX_X - SLIDER_MIN_X) / 4, SLIDER_MIN_X - 40);
    assert.equal(await bb3.queryInt("DISP:BRIG?"), 0);

    assert.deepEqual(await bb3.errors(), []);
});
