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

// The picture of the coupling on the page Tracking & coupling
// (src/bb3/coupling/coupling_picture.cpp): it shows the coupling selected in
// the dropdown, before Set. With BB3_TEST_PICTURES=<folder> the pictures are
// written there.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";

import { test } from "../lib/bb3test.mjs";
import { INTERNAL_PAGE, MENU_TRACKING, PAGE, openMainMenu, touch, waitForPage } from "../lib/gui.mjs";

const COUPLINGS = ["NONE", "CGND", "SRA", "PAR1_2", "PAR1_3", "SER"];

// display coordinates
const DROPDOWN = [600, 71];
const dropdownItem = i => [630, 133 + 56 * i];
const SET = [697, 452];
const DISCARD = [765, 452];

async function openTrackingPage(bb3) {
    await openMainMenu(bb3);
    await touch(bb3, MENU_TRACKING);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_TRACKING, "the tracking and coupling page");
}

async function selectCoupling(bb3, coupling) {
    await touch(bb3, DROPDOWN);
    await waitForPage(bb3, page => page === INTERNAL_PAGE.SELECT_FROM_ENUM, "the couplings");
    await touch(bb3, dropdownItem(COUPLINGS.indexOf(coupling)));
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_TRACKING, "the tracking and coupling page");
}

async function picture(bb3, name) {
    const image = await bb3.screenshot();
    if (process.env.BB3_TEST_PICTURES) {
        fs.writeFileSync(path.join(process.env.BB3_TEST_PICTURES, `${name}.jpg`), image);
    }
    return image;
}

test("coupling picture: every coupling of the dropdown has its own", { slots: { 1: "dcp405plus", 2: "dcp405plus", 4: "dcp405plus" }, simOnly: true }, async bb3 => {
    await openTrackingPage(bb3);
    const uncoupled = await picture(bb3, "coupling-NONE");

    const pictures = [uncoupled];
    for (const coupling of COUPLINGS.slice(1)) {
        await selectCoupling(bb3, coupling);
        const image = await picture(bb3, `coupling-${coupling}`);
        assert.ok(pictures.every(other => !other.equals(image)), `${coupling} has the picture of another coupling`);
        pictures.push(image);
        // only selected
        assert.equal(await bb3.query("INST:COUP:TRAC?"), "NONE");
    }

    await selectCoupling(bb3, "NONE");
    assert.ok((await picture(bb3, "coupling-NONE-again")).equals(uncoupled), "None again");

    await selectCoupling(bb3, "SER");
    await touch(bb3, SET);
    await waitForPage(bb3, page => page === PAGE.MAIN_MENU, "the main menu after Set");
    assert.equal(await bb3.query("INST:COUP:TRAC?"), "SER");
});

test("coupling picture: also without the modules of the coupling", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    await openTrackingPage(bb3);
    let last = await picture(bb3, "coupling-one-module-NONE");
    for (const coupling of COUPLINGS.slice(1)) {
        await selectCoupling(bb3, coupling);
        const image = await picture(bb3, `coupling-one-module-${coupling}`);
        assert.ok(!image.equals(last), coupling);
        last = image;
    }
    await touch(bb3, DISCARD);
    assert.equal(await bb3.query("INST:COUP:TRAC?"), "NONE");
});
