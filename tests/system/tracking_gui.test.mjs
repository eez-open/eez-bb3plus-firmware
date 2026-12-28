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

// The tracked channels on the page Tracking & coupling
// (src/bb3/tracking/tracking-gui.cpp). With BB3_TEST_PICTURES=<folder> the
// pictures of the page are written there.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";

import { test } from "../lib/bb3test.mjs";
import { MENU_TRACKING, PAGE, drag, openMainMenu, touch, waitForPage } from "../lib/gui.mjs";

// display coordinates
const FIRST_CHANNEL = [720, 382]; // the page isn't scrolled, no coupling
const SET = [697, 452];
const SECOND_CHANNEL_SCROLLED = [720, 350]; // scrolled to the end

async function openTrackingPage(bb3) {
    await openMainMenu(bb3);
    await touch(bb3, MENU_TRACKING);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_TRACKING, "the tracking and coupling page");
}

async function picture(bb3, name) {
    const image = await bb3.screenshot();
    if (process.env.BB3_TEST_PICTURES) {
        fs.writeFileSync(path.join(process.env.BB3_TEST_PICTURES, `${name}.jpg`), image);
    }
    return image;
}

test("tracking page: two channels can be tracked", { slots: { 1: "dcp405plus", 2: "dcp405plus" }, simOnly: true }, async bb3 => {
    await openTrackingPage(bb3);
    const off = await picture(bb3, "tracking-two-modules");
    await touch(bb3, FIRST_CHANNEL);
    assert.ok(!(await picture(bb3, "tracking-two-modules-CH1")).equals(off), "the switch of CH1");

    // to the end of the page: the second channel is above the note
    await drag(bb3, [400, 400], [400, 60], 600);
    await picture(bb3, "tracking-two-modules-scrolled");
    await touch(bb3, SECOND_CHANNEL_SCROLLED);
    await picture(bb3, "tracking-two-modules-CH1-CH2");
    await touch(bb3, SET);
    await waitForPage(bb3, page => page === PAGE.MAIN_MENU, "the main menu after Set");
    assert.equal(await bb3.query("OUTP:TRAC? (@101,201)"), "1,1");
});

test("tracking page: one power channel can't be tracked", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    await openTrackingPage(bb3);
    const page = await picture(bb3, "tracking-one-module");
    await touch(bb3, FIRST_CHANNEL);
    assert.ok((await picture(bb3, "tracking-one-module-touched")).equals(page), "there is no switch");

    await bb3.expectError("OUTP:TRAC ALL", -224);
    await bb3.expectError("OUTP:TRAC (@101)", -224);
    assert.equal(await bb3.query("OUTP:TRAC? (@101)"), "0");
});
