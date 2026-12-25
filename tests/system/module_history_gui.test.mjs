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

// The history opened from the slot view of a module is shown the way it was shown the last time for that
// module, whatever the history opened from the settings and the other modules show (src/bb3/history/saved_view.h). After
// a restart it follows the newest data again.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { AXIS_MODE } from "../lib/dlog.mjs";
import {
    PAGE, USER_SWITCH_1, USER_SWITCH_2, activePage, enterOnKeypad, openHistory, touch, touchWindow, waitForGui, waitForPage
} from "../lib/gui.mjs";
import { afterRestart, moduleView, withPictures } from "../lib/saved_view.mjs";

// display coordinates: the button of the history in the first two columns of the main page
const SLOT_HISTORY = [[230, 314], [494, 314]];
// the bar of the history page
const BACK = [32, 452];
const ZOOM_OUT = [511, 452];
const LIVE = [642, 452];
const MENU = [712, 452];
const DRAWER = [770, 452];
// the menu
const ANALYSIS = [318, 212];
// the drawer: a trace, a tab, the buttons below the traces
const trace = i => [600, 76 + 56 * i];
const MEASURE_TAB = [749, 24];
const OVERLAY = [726, 390];
// the page of a trace: per division, a color, Remove, Close
const TRACE_PER_DIVISION = [240, 198];
const traceColor = i => [421 + 51 * (i % 6), 95 + 51 * Math.floor(i / 6)];
const TRACE_CLOSE = [692, 42];
// the analysis page: the bar, the drawer
const SPECTRUM = [192, 452];
const HARMONICS = [307, 452];
const ANALYSIS_ZOOM_IN = [450, 452];
const SETUP_TAB = [730, 24];
const CHOICES_BACK = [544, 72];
const setting = i => [650, 72 + 47 * i];
const choice = i => [650, 124 + 56 * i];
const TRACE = 0;

const slots = { 1: "dcp405plus", 2: "dcp405plus" };

const isHistory = page => page === PAGE.HISTORY;
const isAnalysis = page => page === PAGE.ANALYSIS;

// the settings of the history opened from the settings
const mainSettings = bb3 => fs.readFileSync(path.join(bb3.sim.stateDir, "storage", "config.txt"), "utf8")
    .match(/^\[(history_(view|trace|scale)|analysis)[^[]*/gm)?.join("");

// The button is shown when the output was on.
async function outputsOn(bb3) {
    for (const command of ["INST:SEL CH1", "VOLT 5", "CURR 1", "INST:SEL CH2", "VOLT 5", "CURR 1", "OUTP ON,(@101,201)"]) {
        await bb3.write(command);
    }
    await sleep(2000);
}

// The history of the settings stays open, on another page if open(bb3) opens one. Returns its settings, once
// they are kept.
async function openMain(bb3, open) {
    await openHistory(bb3);
    await touch(bb3, ZOOM_OUT);
    await open?.(bb3);
    await touchWindow(bb3, USER_SWITCH_2);
    await waitForPage(bb3, page => page === PAGE.MAIN, "the main page");
    await sleep(2000);
    const settings = mainSettings(bb3);
    assert.match(settings, /history_view/);
    return settings;
}

async function moduleKeys(bb3) {
    const keys = [...(await bb3.query("SENS:HIST:CAT?")).matchAll(/"([^"]*)","u.mon"/g)].map(match => match[1]);
    assert.equal(keys.length, 2);
    return keys;
}

async function openFromSlot(bb3, slot) {
    await touch(bb3, SLOT_HISTORY[slot - 1]);
    await waitForPage(bb3, isHistory, `the history of slot ${slot}`);
    await sleep(1000);
}

async function close(bb3) {
    await touch(bb3, BACK);
    await waitForPage(bb3, page => page === PAGE.MAIN, "the main page");
}

async function openAnalysis(bb3) {
    await touch(bb3, MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_MENU, "the menu");
    await touch(bb3, ANALYSIS);
    await waitForPage(bb3, isAnalysis, "the analysis");
}

async function closeAnalysis(bb3) {
    await touch(bb3, BACK);
    await waitForPage(bb3, isHistory, "the history page after the analysis");
}

// The same time, scales, colors, cursors and drawer. The chart that was Live has the edges of the signals drawn
// from other samples than the one that is read again, a pixel left or right.
function assertSameView(image, expected, what) {
    let count = 0;
    for (let i = 0; i < image.pixels.length; i += 3) {
        if (image.pixels.compare(expected.pixels, i, i + 3, i, i + 3) !== 0) {
            count++;
        }
    }
    assert.ok(count < 800, `${what}: ${count} pixels are different`);
}

const chosen = (view, names) => Object.fromEntries(names.map(name => [name, view?.[name]]));

test("history of a module: the time, the traces, the drawer", { slots, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    await outputsOn(bb3);
    const keys = await moduleKeys(bb3);
    const main = await openMain(bb3);
    const names = ["perDivision", "overlay", "drawerIsOpen", "drawerTab", "trace1", "trace1.color", "scale1.mode", "scale1.min", "scale1.max", "trace3"];
    let first;
    let second;
    await withPictures(bb3, async picture => {
        // slot 1: 5 s per division, a scale and a color of U, one lane, stopped
        await openFromSlot(bb3, 1);
        await touch(bb3, ZOOM_OUT);
        await touch(bb3, DRAWER);
        await touch(bb3, trace(0));
        await waitForPage(bb3, page => page === PAGE.HISTORY_TRACE, "the page of U");
        await touch(bb3, traceColor(9));
        await touch(bb3, TRACE_PER_DIVISION);
        if (await activePage(bb3) !== PAGE.NUMERIC_KEYPAD) {
            // the first touch moved the focus
            await touch(bb3, TRACE_PER_DIVISION);
        }
        await waitForPage(bb3, page => page === PAGE.NUMERIC_KEYPAD, "the keypad");
        await enterOnKeypad(bb3, "7");
        await waitForPage(bb3, page => page === PAGE.HISTORY_TRACE, "the page of U again");
        await touch(bb3, TRACE_CLOSE);
        await waitForPage(bb3, isHistory, "the history page again");
        await touch(bb3, OVERLAY);
        await touch(bb3, MEASURE_TAB);
        await touch(bb3, LIVE);
        await touch(bb3, [200, 200]);
        const firstPicture = await picture();
        first = chosen(await moduleView(bb3, keys[0], view => view.drawerTab === "2" && view.overlay === "1"), names);
        assert.equal(first["scale1.mode"], String(AXIS_MODE.FIXED));
        const numDivisions = (Number(first["scale1.max"]) - Number(first["scale1.min"])) / 7;
        assertNear(numDivisions, Math.max(2, Math.round(numDivisions)), { abs: 1e-3 });
        assert.deepEqual(
            chosen(first, ["perDivision", "overlay", "drawerIsOpen", "drawerTab", "trace1", "trace1.color", "trace3"]),
            { perDivision: "5", overlay: "1", drawerIsOpen: "1", drawerTab: "2", trace1: "u.mon", "trace1.color": first["trace1.color"], trace3: "p.mon" }
        );
        assert.notEqual(first["trace1.color"], "0");
        await close(bb3);

        // slot 2: the drawer is closed, as the first time
        await openFromSlot(bb3, 2);
        await touch(bb3, ZOOM_OUT);
        await touch(bb3, ZOOM_OUT);
        await touch(bb3, LIVE);
        const secondPicture = await picture();
        second = chosen(await moduleView(bb3, keys[1], view => view.perDivision === "10"), names);
        assert.deepEqual(second, {
            perDivision: "10", overlay: "0", drawerIsOpen: "0", drawerTab: "0", trace1: "u.mon", "trace1.color": second["trace1.color"],
            "scale1.mode": undefined, "scale1.min": undefined, "scale1.max": undefined, trace3: "p.mon"
        });
        await close(bb3);

        // the one of the settings has its own
        assert.equal(mainSettings(bb3), main);
        assert.notEqual(await openMain(bb3), main);

        // each of them is as it was, also stopped at the same time
        await openFromSlot(bb3, 1);
        assertSameView(await picture(), firstPicture, "slot 1");
        await close(bb3);
        await openFromSlot(bb3, 2);
        assertSameView(await picture(), secondPicture, "slot 2");
        await close(bb3);
    });
    assert.deepEqual(await bb3.errors(), []);

    await afterRestart(bb3, async again => {
        await waitForGui(again);
        await outputsOn(again);
        // a change of one thing: the rest is as before
        await openFromSlot(again, 1);
        await touch(again, ZOOM_OUT);
        const view = await moduleView(again, keys[0], view => view.perDivision === "10");
        assert.deepEqual(chosen(view, names), { ...first, perDivision: "10" });
        await close(again);
        await openFromSlot(again, 2);
        await touch(again, DRAWER);
        assert.deepEqual(chosen(await moduleView(again, keys[1], view => view.drawerIsOpen === "1"), names), { ...second, drawerIsOpen: "1" });
        await close(again);
    });
});

test("history of a module: the analysis", { slots, env: { DCP405PLUS_TEST_SINE_HZ: "50" }, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    await outputsOn(bb3);
    const keys = await moduleKeys(bb3);
    // an analysis is left open there
    const main = await openMain(bb3, openAnalysis);
    const names = ["analysis.view", "analysis.drawerTab", "analysis.liveTime", "zoom.trace", "zoom.trace.source"];
    const expected = [
        { "analysis.view": "2", "analysis.drawerTab": "1", "analysis.liveTime": "1", "zoom.trace": "i.mon", "zoom.trace.source": keys[0] },
        { "analysis.view": "1", "analysis.drawerTab": "0", "analysis.liveTime": "1", "zoom.trace": "u.mon", "zoom.trace.source": keys[1] }
    ];
    await withPictures(bb3, async picture => {
        // slot 1: the harmonics of I
        await openFromSlot(bb3, 1);
        await touch(bb3, LIVE);
        await openAnalysis(bb3);
        await touch(bb3, SETUP_TAB);
        await touch(bb3, setting(TRACE));
        await touch(bb3, choice(1));
        await touch(bb3, CHOICES_BACK);
        await touch(bb3, HARMONICS);
        await moduleView(bb3, keys[0], view => view["analysis.view"] === "2" && view["zoom.trace"] === "i.mon");
        await closeAnalysis(bb3);
        await close(bb3);

        // slot 2: the spectrum of U, zoomed
        await openFromSlot(bb3, 2);
        await touch(bb3, LIVE);
        await openAnalysis(bb3);
        await touch(bb3, SPECTRUM);
        await touch(bb3, ANALYSIS_ZOOM_IN);
        const zoomed = await picture();
        await closeAnalysis(bb3);
        await close(bb3);

        for (const [i, key] of keys.entries()) {
            const view = await moduleView(bb3, key, view => view["analysis.view"] === expected[i]["analysis.view"]);
            assert.deepEqual(chosen(view, names), expected[i], `slot ${i + 1}`);
        }
        assert.equal(mainSettings(bb3), main);

        // the same samples again
        await openFromSlot(bb3, 2);
        await openAnalysis(bb3);
        assert.ok((await picture()).equals(zoomed), "the spectrum again");
        await closeAnalysis(bb3);
        await close(bb3);

        // not an analysis of a module: the page below it
        await touchWindow(bb3, USER_SWITCH_1);
        await waitForPage(bb3, isHistory, "the history of the settings");
        await touch(bb3, BACK);
        await touchWindow(bb3, USER_SWITCH_2);
        await waitForPage(bb3, page => page === PAGE.MAIN, "the main page");
    });
    assert.deepEqual(await bb3.errors(), []);

    await afterRestart(bb3, async again => {
        await waitForGui(again);
        await outputsOn(again);
        await openFromSlot(again, 1);
        await openAnalysis(again);
        await touch(again, SPECTRUM);
        const view = await moduleView(again, keys[0], view => view["analysis.view"] === "1");
        assert.deepEqual(chosen(view, names), { ...expected[0], "analysis.view": "1" });
    });
});

test("history of a module: without the history it is kept until the restart", {
    slots, simOnly: true,
    // the folder can't be made
    beforeStart: stateDir => fs.writeFileSync(path.join(stateDir, "history"), "")
}, async bb3 => {
    await waitForGui(bb3);
    await outputsOn(bb3);
    await withPictures(bb3, async picture => {
        await openFromSlot(bb3, 1);
        await touch(bb3, DRAWER);
        await touch(bb3, trace(1));
        await waitForPage(bb3, page => page === PAGE.HISTORY_TRACE, "the page of I");
        await touch(bb3, traceColor(4));
        await touch(bb3, TRACE_CLOSE);
        await waitForPage(bb3, isHistory, "the history page again");
        await touch(bb3, LIVE);
        const first = await picture();
        await close(bb3);
        await openFromSlot(bb3, 2);
        await touch(bb3, LIVE);
        assert.ok(!(await picture()).equals(first));
        await close(bb3);
        await openFromSlot(bb3, 1);
        assert.ok((await picture()).equals(first));
    });
});
