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

// The menu of the sections (Overview, Digital inputs, ...) in the slot views of
// the MIO168+ and the BIO2210: a tap on the title in the column view, on the
// menu icon under the slot number in the row view, on the section in the max
// view. The section shown is checked with a tap on DOUT1 of the section Digital
// outputs.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import {
    PAGE, SECTION_MENU, activePage, openSectionMenu, selectSection, showAllOnMainPage, touch, waitForGui, waitForPage
} from "../lib/gui.mjs";

const OVERVIEW = 0;
const DIGITAL_OUTPUTS = 2;

// The views of slot 1: DOUT1 in the section Digital outputs, in display
// coordinates (in the Overview there is no digital output at this point)
const VIEWS = [
    {
        name: "column view",
        layout: 0,
        dout1: [225, 125],
    },
    {
        name: "row view",
        layout: 2,
        dout1: [90, 142],
    },
    {
        name: "max view",
        layout: 4,
        dout1: [56, 315],
    },
];

// taps DOUT1 of the section Digital outputs, true if the output has changed
async function toggleDout1(bb3, view) {
    const before = await bb3.queryInt("SOUR:DIG:DATA?");
    await touch(bb3, view.dout1);
    await sleep(200);
    if ((await activePage(bb3)) !== PAGE.MAIN) {
        // the ranges of AIN1 of the MIO168+ in the Overview of the column view
        await touch(bb3, [780, 240]);
        await waitForPage(bb3, page => page === PAGE.MAIN, "the main page");
    }
    const after = await bb3.queryInt("SOUR:DIG:DATA?");
    assert.ok(after === before || after === (before ^ 1), `${before} -> ${after}`);
    return after !== before;
}

for (const module of ["mio168plus", "bio2210"]) {
    for (const view of VIEWS) {
        const options = {
            slots: { 1: module },
            simOnly: true,
            beforeStart: showAllOnMainPage(`layout=${view.layout}`),
        };
        // the channel of the digital outputs is the second one of both modules
        const start = async bb3 => {
            await waitForGui(bb3);
            await bb3.write("INST:SEL (@102)");
        };

        test(`${module} ${view.name}: the menu shows another section`, options, async bb3 => {
            await start(bb3);
            assert.equal(await toggleDout1(bb3, view), false, "Overview at the start");
            // the menu opens wherever the title is tapped
            let section = OVERVIEW;
            for (const point of SECTION_MENU[view.layout].menu) {
                section = section === OVERVIEW ? DIGITAL_OUTPUTS : OVERVIEW;
                await selectSection(bb3, view.layout, section, point);
                assert.equal(await toggleDout1(bb3, view), section === DIGITAL_OUTPUTS, `section ${section}, from ${point}`);
            }
            // a tap outside of the menu closes it
            await selectSection(bb3, view.layout, DIGITAL_OUTPUTS);
            await openSectionMenu(bb3, SECTION_MENU[view.layout].menu[0]);
            await touch(bb3, [780, 240]);
            await waitForPage(bb3, page => page === PAGE.MAIN, "the main page");
            assert.equal(await toggleDout1(bb3, view), true, "the section after a tap outside of the menu");
            assert.deepEqual(await bb3.errors(), []);
        });
    }
}

test("the section is saved in the profile", {
    slots: { 1: "mio168plus" },
    simOnly: true,
    beforeStart: showAllOnMainPage(`layout=${VIEWS[0].layout}`),
}, async bb3 => {
    const view = VIEWS[0];
    await waitForGui(bb3);
    await bb3.write("INST:SEL (@102)");
    await selectSection(bb3, view.layout, DIGITAL_OUTPUTS);
    await bb3.write("*SAV 1");
    await selectSection(bb3, view.layout, OVERVIEW);
    await bb3.write("*RCL 1");
    await sleep(1000);
    await bb3.write("INST:SEL (@102)");
    assert.equal(await toggleDout1(bb3, view), true);
    assert.deepEqual(await bb3.errors(), []);
});
