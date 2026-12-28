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


// The history page (src/bb3/history/history_view.h): the time, the cursors, what
// is done with the time between them, the traces and the saved view. What the
// page shows is checked by what its menu does: the times of the protected range,
// of the bookmark and of the file.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, configValue, test } from "../lib/bb3test.mjs";
import { readRecording } from "../lib/dlog.mjs";
import {
    PAGE, USER_SWITCH_1, USER_SWITCH_2, activePage, drag, openHistory, pinch, showAllOnMainPage, touch, touchWindow, waitForGui,
    waitForNoToast, waitForPage, waitForToast
} from "../lib/gui.mjs";
import { PushClient, stableDisplayImage } from "../lib/push.mjs";

// display coordinates: the bar
const BACK = [32, 452];
const START = [269, 452];
const TIME_PER_DIVISION = [431, 452];
const ZOOM_OUT = [511, 452];
const ZOOM_IN = [567, 452];
const LIVE = [642, 452];
const MENU = [712, 452];
const DRAWER = [770, 452];
// the menu
const ADD_BOOKMARK = [318, 268];
const SAVE_AS_DLOG = [626, 268];
const PROTECT = [626, 324];
const DELETE = [626, 380];
// the drawer
const EVENTS_TAB = [656, 24];
const MEASURE_TAB = [749, 24];
// Traces
const ADD_TRACES = [594, 330];
// Set of the popup with the date
const DATE_SET = [516, 332];
// 10 min on the page with the times per division
const STEP_10_MIN = [160, 376];
// a row of the page with all the fields
const catalogRow = i => [300, 28 + 56 * i];
// the text keypad
const KEY_A = [98, 294];
const KEYPAD_OK = [678, 422];
// the button of the toast, Yes of the question
const TOAST_BUTTON = [399, 160];
const YES = [576, 306];
// the button of the history in the first two columns of the main page (slot_view_vert of the
// DCP405+)
const SLOT_HISTORY = [[230, 314], [494, 314]];

const PIXELS_PER_DIVISION = 80;

const viewConfig = text => stateDir => fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), text);

async function outputOn(bb3) {
    for (const command of ["INST:SEL CH1", "VOLT 5", "CURR 1", "OUTP ON,(@101)"]) {
        await bb3.write(command);
    }
}

async function chooseInMenu(bb3, item) {
    await touch(bb3, MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_MENU, "the menu");
    await touch(bb3, item);
}

async function protectedRanges(bb3) {
    const values = (await bb3.query("SENS:HIST:PROT?")).split(",");
    const ranges = [];
    for (let i = 1; i + 2 < values.length; i += 3) {
        ranges.push({ from: parseFloat(values[i]), to: parseFloat(values[i + 1]), fromText: values[i], toText: values[i + 1] });
    }
    assert.equal(ranges.length, parseInt(values[0]));
    return ranges;
}

async function removeProtection(bb3) {
    for (const { fromText, toText } of await protectedRanges(bb3)) {
        await bb3.write(`SENS:HIST:PROT:DEL ${fromText},${toText}`);
    }
}

// the range of the menu, by protecting it
async function menuRange(bb3) {
    await removeProtection(bb3);
    await waitForNoToast(bb3);
    await chooseInMenu(bb3, PROTECT);
    assert.match(await waitForToast(bb3, "Protected"), /^Protected/);
    const ranges = await protectedRanges(bb3);
    assert.equal(ranges.length, 1);
    return ranges[0];
}

const timePerDivision = async (bb3, expected) =>
    assert.equal(await configValue(bb3, "history_view", "timePerDivision", String(expected)), String(expected));

const traceField = async (bb3, number, expected) =>
    assert.equal(await configValue(bb3, `history_trace${number}`, "field", `"${expected}"`), `"${expected}"`);

test("history page: the encoder moves the start when the page is opened", {
    slots: { 1: "dcp405plus" }, simOnly: true,
    beforeStart: viewConfig("[history_view]\n\ttimePerDivision=60\n\tdrawerIsOpen=0\n")
}, async bb3 => {
    await outputOn(bb3);
    await openHistory(bb3);
    // Start has the focus, not the chart before it: no cursor is set
    await bb3.write("SIMU:ENC -10");
    await sleep(400);
    const shown = await menuRange(bb3);
    assertNear(shown.to - shown.from, 800 * 60 / PIXELS_PER_DIVISION, { abs: 0.1 });
    await bb3.write("SIMU:ENC -10");
    await sleep(400);
    assertNear((await menuRange(bb3)).from, shown.from - 80 * 60 / PIXELS_PER_DIVISION, { abs: 0.1 });
});

test("history page: the cursors and what is done with the time between them", {
    slots: { 1: "dcp405plus" }, simOnly: true,
    beforeStart: viewConfig("[history_view]\n\ttimePerDivision=2\n\tdrawerIsOpen=1\n\tdrawerTab=2\n")
}, async bb3 => {
    const secondsPerPixel = 2 / PIXELS_PER_DIVISION;
    await outputOn(bb3);
    await openHistory(bb3);
    // the first traces are the values of the first module
    for (const [i, field] of ["u.mon", "i.mon", "p.mon"].entries()) {
        await traceField(bb3, i + 1, field);
    }
    await sleep(3000);

    // a drag stops the chart, it goes 1 s back
    await drag(bb3, [300, 200], [340, 200]);
    let shown = await menuRange(bb3);
    assertNear(shown.to - shown.from, 520 * secondsPerPixel, { abs: 0.01 });
    await sleep(500);
    assertNear((await menuRange(bb3)).from, shown.from, { abs: 1e-3 });

    // Start: the encoder changes the first field of its popup, the day, and not the field
    // below it
    await touch(bb3, START);
    await touch(bb3, START);
    await waitForPage(bb3, page => page === PAGE.HISTORY_DATE, "the date");
    await bb3.write("SIMU:ENC -1");
    await sleep(400);
    await touch(bb3, DATE_SET);
    assertNear((await menuRange(bb3)).from, Math.floor(shown.from) - 86400, { abs: 1e-3 });
    // Start has the focus again, a detent is 8 pixels
    await bb3.write("SIMU:ENC 1");
    await sleep(400);
    assertNear((await menuRange(bb3)).from, Math.floor(shown.from) - 86400 + 8 * secondsPerPixel, { abs: 1e-3 });
    await touch(bb3, LIVE);
    await sleep(500);
    await drag(bb3, [300, 200], [340, 200]);
    shown = await menuRange(bb3);

    // the first tap sets A, the second one B
    await touch(bb3, [120, 200]);
    await touch(bb3, [420, 200]);
    const range = await menuRange(bb3);
    assertNear(range.from, shown.from + 120 * secondsPerPixel, { abs: 0.03 });
    assertNear(range.to, shown.from + 420 * secondsPerPixel, { abs: 0.03 });

    // the encoder moves the cursor of the last tap by the pixels
    for (let i = 0; i < 4; i++) {
        await bb3.write("SIMU:ENC -1");
        await sleep(400);
    }
    const moved = await menuRange(bb3);
    assertNear(moved.from, range.from, { abs: 1e-3 });
    assertNear(moved.to, range.to - 4 * secondsPerPixel, { abs: 1e-3 });

    // the bookmark is at the cursor
    await chooseInMenu(bb3, ADD_BOOKMARK);
    await waitForPage(bb3, page => page !== PAGE.HISTORY_MENU && page !== PAGE.HISTORY, "the keypad");
    await touch(bb3, KEY_A);
    await touch(bb3, KEYPAD_OK);
    await waitForPage(bb3, page => page === PAGE.HISTORY, "the history page");
    const bookmark = (await bb3.query("SENS:HIST:EVEN? 4000000000,0,1000")).match(/([\d.]+),"BOOKMARK",.*?,"a"/);
    assert.ok(bookmark, "the bookmark");
    assertNear(parseFloat(bookmark[1]), moved.to, { abs: 2e-3 });

    // a protected time is not deleted
    await waitForNoToast(bb3);
    await chooseInMenu(bb3, DELETE);
    await touch(bb3, YES);
    assert.match(await waitForToast(bb3, "protected"), /protected/);

    assert.deepEqual(await bb3.errors(), []);
});

test("history page: a DLOG file, deleting, the time per division and the saved view", {
    slots: { 1: "dcp405plus" }, simOnly: true,
    beforeStart: viewConfig("[history_view]\n\ttimePerDivision=1\n\tdrawerIsOpen=0\n")
}, async bb3 => {
    await outputOn(bb3);
    await openHistory(bb3);
    await sleep(5000);

    await chooseInMenu(bb3, SAVE_AS_DLOG);
    const message = await waitForToast(bb3, "Saved as");
    const file = message.match(/\/Recordings\/(History .*\.dlog)/)?.[1];
    assert.ok(file, message);
    const recording = readRecording(path.join(bb3.sim.stateDir, "storage", "Recordings", file));
    assert.equal(recording.columns.length, 3);
    await touch(bb3, TOAST_BUTTON);
    // the file is on the same page: its menu has nothing to delete, Back is the history again
    await touch(bb3, MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_FILE_MENU, "the menu of the file");
    await touch(bb3, [100, 100]);
    await touch(bb3, BACK);
    assert.equal(await activePage(bb3), PAGE.HISTORY);

    const source = (await bb3.query("SENS:HIST:CAT?")).match(/"(DCP405\+[^"]*)","u\.mon"/)[1];
    const isEmpty = async (from, to) => (await bb3.query(`SENS:HIST:DATA? "${source}","u.mon",${from},${to},10`)).startsWith("0");
    const range = await menuRange(bb3);
    await removeProtection(bb3);
    assert.ok(!(await isEmpty(range.to - 3, range.to - 2)));
    await waitForNoToast(bb3);
    await chooseInMenu(bb3, DELETE);
    await touch(bb3, YES);
    assert.equal(await waitForToast(bb3, "Deleted"), "Deleted");
    assert.ok(await isEmpty(range.to - 3, range.to - 2));

    await touch(bb3, ZOOM_IN);
    await timePerDivision(bb3, 0.5);
    // the encoder, then the page with all of them
    await touch(bb3, TIME_PER_DIVISION);
    await bb3.write("SIMU:ENC 1");
    await timePerDivision(bb3, 1);
    await touch(bb3, TIME_PER_DIVISION);
    await waitForPage(bb3, page => page === PAGE.HISTORY_TIME_STEPS, "the times per division");
    await touch(bb3, STEP_10_MIN);
    await timePerDivision(bb3, 600);
    await touch(bb3, DRAWER);
    assert.equal(await configValue(bb3, "history_view", "drawerIsOpen", "1"), "1");
    assert.deepEqual(await bb3.errors(), []);

    await bb3.sim.kill();
    const again = await bb3.sim.startAgain();
    again.sim = bb3.sim;
    try {
        await openHistory(again);
        await touch(again, ZOOM_IN);
        await timePerDivision(again, 300);
        assert.deepEqual(await again.errors(), []);
    } finally {
        again.close();
    }
});

test("history page: more traces, not opened by the live chart", {
    slots: { 1: "dcp405plus", 2: "mio168plus" }, simOnly: true,
    beforeStart: viewConfig(
        "[slot_view]\n\tlayout=4\n\tdisplayModeFullSize=2\n[history_view]\n\ttimePerDivision=2\n\tdrawerIsOpen=1\n"
    )
}, async bb3 => {
    await waitForGui(bb3);
    const mainPage = await activePage(bb3);
    await outputOn(bb3);
    await sleep(1500);
    await touch(bb3, [400, 330]);
    assert.equal(await bb3.query("OUTP? (@101)"), "0");
    assert.equal(await activePage(bb3), mainPage);

    await openHistory(bb3);
    for (const [i, field] of ["u.mon", "i.mon", "p.mon"].entries()) {
        await traceField(bb3, i + 1, field);
        assert.match(await configValue(bb3, `history_trace${i + 1}`, "source", ""), /DCP405\+/);
    }

    // U off, DIN of the other module on: the headings are rows too
    await touch(bb3, ADD_TRACES);
    await waitForPage(bb3, page => page === PAGE.HISTORY_CATALOG, "the fields");
    await touch(bb3, catalogRow(1));
    await traceField(bb3, 1, "i.mon");
    await touch(bb3, catalogRow(5));
    await traceField(bb3, 3, "din");
    await touch(bb3, BACK);
    assert.equal(await activePage(bb3), PAGE.HISTORY);
    assert.deepEqual(await bb3.errors(), []);
});

test("history page: opened from a slot view it has its own view", {
    slots: { 1: "dcp405plus", 2: "dcp405plus" }, simOnly: true,
    beforeStart: viewConfig(
        "[history_view]\n\ttimePerDivision=300\n\tdrawerIsOpen=1\n" +
        '[history_trace1]\n\tsource="OTHER"\n\tfield="u.mon"\n'
    )
}, async bb3 => {
    await waitForGui(bb3);
    const mainPage = await activePage(bb3);
    const savedView = () => fs.readFileSync(path.join(bb3.sim.stateDir, "storage", "config.txt"), "utf8")
        .match(/^\[history_(view|trace|scale)[^[]*/gm).join("");
    const saved = savedView();

    const shownTime = async () => {
        const range = await menuRange(bb3);
        return range.to - range.from;
    };
    async function openFromSlot(slot) {
        await touch(bb3, SLOT_HISTORY[slot - 1]);
        await waitForPage(bb3, page => page === PAGE.HISTORY, "the history page");
        await sleep(1000);
    }
    async function checkTraces(slot, columnCount) {
        await waitForNoToast(bb3);
        await chooseInMenu(bb3, SAVE_AS_DLOG);
        const file = (await waitForToast(bb3, "Saved as")).match(/\/Recordings\/(History .*\.dlog)/)[1];
        const { columns } = readRecording(path.join(bb3.sim.stateDir, "storage", "Recordings", file));
        assert.deepEqual(columns.map(column => column.slot), Array(columnCount).fill(slot));
        // a tap beside the toast closes it
        await touch(bb3, [300, 30]);
        await waitForNoToast(bb3);
    }

    await bb3.write("OUTP ON,(@101)");
    await sleep(2000);

    // the history opened from the settings stays open there
    await openHistory(bb3);
    const mainTime = await shownTime();
    assert.ok(mainTime > 1000, String(mainTime));
    await touchWindow(bb3, USER_SWITCH_2);
    await waitForPage(bb3, page => page === mainPage, "the main page");

    await openFromSlot(1);
    assertNear(await shownTime(), 20, { abs: 0.1 });
    await checkTraces(1, 3);
    await touch(bb3, ZOOM_OUT);
    await touch(bb3, ZOOM_OUT);
    assertNear(await shownTime(), 100, { abs: 0.5 });
    await touch(bb3, DRAWER);
    await sleep(500);
    await touch(bb3, ADD_TRACES);
    await waitForPage(bb3, page => page === PAGE.HISTORY_CATALOG, "the fields");
    await touch(bb3, catalogRow(1));
    await touch(bb3, BACK);
    await waitForPage(bb3, page => page === PAGE.HISTORY, "the history page");
    await checkTraces(1, 2);

    // the one of the settings again
    await touchWindow(bb3, USER_SWITCH_1);
    await waitForPage(bb3, page => page === PAGE.HISTORY, "the history page");
    await sleep(1000);
    assertNear(await shownTime(), mainTime, { abs: 1 });
    await touchWindow(bb3, USER_SWITCH_2);
    await waitForPage(bb3, page => page === mainPage, "the main page");
    assert.equal(await bb3.query("OUTP? (@101)"), "1");

    // the output is off again; the traces and the time are the last ones of the module
    await bb3.write("OUTP OFF,(@101)");
    await sleep(500);
    await openFromSlot(1);
    // (the drawer is open)
    assertNear(await shownTime(), 65, { abs: 0.5 });
    await checkTraces(1, 2);
    await touch(bb3, BACK);
    await waitForPage(bb3, page => page === mainPage, "the main page");
    assert.equal(await bb3.query("OUTP? (@101)"), "0");

    // the other module has its own, the first time U, I and P
    await openFromSlot(2);
    assertNear(await shownTime(), 20, { abs: 0.1 });
    await checkTraces(2, 3);
    await touch(bb3, BACK);
    await waitForPage(bb3, page => page === mainPage, "the main page");
    assert.equal(await bb3.query("OUTP? (@201)"), "0");

    await sleep(2000);
    assert.equal(savedView(), saved);
    assert.deepEqual(await bb3.errors(), []);
});

test("history page: Live follows down to 50 ms per division, a tap on it stops the chart", {
    slots: { 1: "dcp405plus" }, simOnly: true,
    beforeStart: viewConfig("[history_view]\n\ttimePerDivision=0.5\n")
}, async bb3 => {
    await waitForGui(bb3);
    const isLive = async () => {
        const { to } = await menuRange(bb3);
        await sleep(1000);
        return (await menuRange(bb3)).to > to + 0.5;
    };
    // it moves evenly: always about as late
    const checkLate = async maxLate => {
        const late = [];
        for (let i = 0; i < 5; i++) {
            await removeProtection(bb3);
            await waitForNoToast(bb3);
            await touch(bb3, MENU);
            await waitForPage(bb3, page => page === PAGE.HISTORY_MENU, "the menu");
            const time = Date.now() / 1000;
            await touch(bb3, PROTECT);
            await waitForToast(bb3, "Protected");
            late.push(time - (await protectedRanges(bb3))[0].to);
        }
        assert.ok(Math.max(...late) < maxLate && Math.max(...late) - Math.min(...late) < 0.7, `${late} s late`);
    };

    // only the samples of a slow rule: the output is off
    const source = (await bb3.query("SENS:HIST:CAT?")).match(/"(DCP405[^"]*)"/)[1];
    await bb3.write(`SENS:HIST:RULE "${source}","slow","u.mon,i.mon,p.mon","",1,0,0,0,0`);
    await sleep(4000);
    await openHistory(bb3);
    for (const step of [0.2, 0.1, 0.05]) {
        await touch(bb3, ZOOM_IN);
        await timePerDivision(bb3, step);
    }
    await checkLate(2);

    // the samples
    await outputOn(bb3);
    await sleep(4000);
    await checkLate(0.7);

    await touch(bb3, ZOOM_IN);
    await timePerDivision(bb3, 0.02);
    assert.ok(!(await isLive()));
    await touch(bb3, LIVE);
    await timePerDivision(bb3, 0.05);
    assert.ok(await isLive());
    await touch(bb3, LIVE);
    const { from, to } = await menuRange(bb3);
    await sleep(1000);
    const later = await menuRange(bb3);
    assert.deepEqual([later.from, later.to], [from, to]);
    await touch(bb3, LIVE);
    assert.ok(await isLive());
    assert.deepEqual(await bb3.errors(), []);
});

// How much longer the time before is, by two fingers.
function assertZoom(before, after, { least, most }, what) {
    const zoom = (before.to - before.from) / (after.to - after.from);
    assert.ok(zoom >= least && zoom <= most, `${what}: ${zoom} times, not ${least} - ${most}`);
}

test("history page: two fingers zoom the time that is between them", {
    slots: { 1: "dcp405plus" }, simOnly: true,
    beforeStart: viewConfig("[history_view]\n\ttimePerDivision=2\n\tdrawerIsOpen=1\n\tdrawerTab=2\n")
}, async bb3 => {
    await outputOn(bb3);
    await openHistory(bb3);
    await sleep(2000);
    await touch(bb3, LIVE);
    const start = await menuRange(bb3);
    assertNear(start.to - start.from, 13, { abs: 0.1 });
    // beside the drawer
    const CHART_WIDTH = 520;
    const timeAt = ({ from, to }, x) => from + (to - from) * x / CHART_WIDTH;
    const checkMiddle = (before, x, after, x2) =>
        // the fingers are some pixels before the end in the last frame, their middle moves by 50 or not at all
        assertNear(timeAt(after, x2), timeAt(before, x), { abs: 20 * (after.to - after.from) / CHART_WIDTH });

    // the fingers move apart, and to the right
    let range = await pinch(bb3, [[200, 200], [300, 200]], [[100, 200], [500, 200]]);
    const near = await menuRange(bb3);
    assertZoom(start, near, range, "apart");
    checkMiddle(start, 250, near, 300);
    // the buttons go on from the next longer time per division
    await timePerDivision(bb3, 1);

    // one above the other, back
    range = await pinch(bb3, [[260, 60], [260, 360]], [[260, 160], [260, 260]]);
    const far = await menuRange(bb3);
    assertZoom(near, far, range, "together");
    checkMiddle(near, 260, far, 260);

    // no finger was a tap: the time of the menu would be the one between two cursors
    const stopped = await menuRange(bb3);
    assertNear(stopped.from, far.from, { abs: 1e-3 });
    assertNear(stopped.to, far.to, { abs: 1e-3 });

    // two taps are two cursors, as before
    await touch(bb3, [120, 200]);
    await touch(bb3, [420, 200]);
    const cursors = await menuRange(bb3);
    assertNear(cursors.from, timeAt(far, 120), { abs: 0.1 });
    assertNear(cursors.to, timeAt(far, 420), { abs: 0.1 });
    // the zoom buttons go on with the times per division
    await touch(bb3, ZOOM_OUT);
    assert.ok([2, 5, 10].includes(Number(await configValue(bb3, "history_view", "timePerDivision", ""))));
    assert.deepEqual(await bb3.errors(), []);
});

test("history page: two fingers zoom a Live chart, it goes on; the zoom of a module is kept", {
    slots: { 1: "dcp405plus" }, simOnly: true
}, async bb3 => {
    await waitForGui(bb3);
    const mainPage = await activePage(bb3);
    await bb3.write("OUTP ON,(@101)");
    await sleep(2000);
    const openFromSlot = async () => {
        await touch(bb3, SLOT_HISTORY[0]);
        await waitForPage(bb3, page => page === PAGE.HISTORY, "the history page");
        await sleep(1000);
    };
    // it follows the newest data
    const liveRange = async what => {
        const { to } = await menuRange(bb3);
        await sleep(1000);
        const range = await menuRange(bb3);
        assert.ok(range.to > to + 0.5, `${what}: it is not Live`);
        assertNear(range.to, Date.now() / 1000, { abs: 4 });
        return range;
    };

    await openFromSlot();
    const start = await liveRange("opened");
    const range = await pinch(bb3, [[300, 200], [400, 200]], [[200, 200], [500, 200]]);
    const near = await liveRange("apart");
    assertZoom(start, near, range, "apart");
    await touch(bb3, BACK);
    await waitForPage(bb3, page => page === mainPage, "the main page");
    await openFromSlot();
    const again = await liveRange("opened again");
    assertNear(again.to - again.from, near.to - near.from, { abs: 1e-3 });

    // too close to follow it: it stops
    await touch(bb3, ZOOM_OUT);
    for (let i = 0; i < 3; i++) {
        await pinch(bb3, [[380, 200], [420, 200]], [[40, 200], [760, 200]]);
    }
    const stopped = await menuRange(bb3);
    await sleep(1000);
    assertNear((await menuRange(bb3)).to, stopped.to, { abs: 1e-3 });
    assert.ok(stopped.to - stopped.from < 0.5, `${stopped.to - stopped.from} s`);
    // Live again, with the shortest time it can follow
    await touch(bb3, LIVE);
    const live = await liveRange("Live again");
    assertNear(live.to - live.from, 0.5, { abs: 1e-3 });
    assert.deepEqual(await bb3.errors(), []);
});

// The longest texts: with 6 decimals, and with the date and the year.
test("history page: the times in the 12-hour format are not cut", {
    slots: { 1: "dcp405plus" }, simOnly: true,
    beforeStart: viewConfig("[history_view]\n\ttimePerDivision=0.0005\n\tdrawerIsOpen=1\n\tdrawerTab=2\n")
}, async bb3 => {
    await waitForGui(bb3);
    await bb3.write("SYST:FORM:TIME 12");
    await openHistory(bb3);
    await touch(bb3, LIVE);
    for (let i = 0; i < 6; i++) {
        await touch(bb3, ZOOM_IN);
    }
    await timePerDivision(bb3, 0.0005);
    await touch(bb3, [200, 200]);
    await touch(bb3, [400, 200]);
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        assert.deepEqual(await push.command("SUBS:DISP 20"), []);
        // there is room on both sides of the time
        const checkRoom = async (name, areas) => {
            await sleep(300);
            const image = await stableDisplayImage(push);
            for (const [left, right, top, bottom] of areas) {
                const colors = new Set();
                for (let y = top; y < bottom; y++) {
                    for (let x = left; x < right; x++) {
                        colors.add(image.pixel(x, y));
                    }
                }
                assert.equal(colors.size, 1, `${name}: the time is in ${left} - ${right}, ${top} - ${bottom}`);
            }
        };
        const startSides = [[198, 201, 452, 467], [379, 382, 452, 467]];
        await checkRoom("start", startSides);
        await checkRoom("cursors", [[557, 564, 66, 98], [557, 564, 118, 150]]);

        for (let i = 0; i < 10; i++) {
            await touch(bb3, ZOOM_OUT);
        }
        await timePerDivision(bb3, 1);
        await touch(bb3, START);
        await touch(bb3, START);
        await waitForPage(bb3, page => page === PAGE.HISTORY_DATE, "the date");
        await bb3.write("SIMU:ENC -365");
        await sleep(400);
        await touch(bb3, DATE_SET);
        await checkRoom("start with the year", startSides);
    } finally {
        push.close();
    }
    assert.deepEqual(await bb3.errors(), []);
});

// A text that is cut ends with an ellipsis: there is nothing above the dots.
test("history page: the scales, the sources and min, max in the drawer are not cut", {
    slots: { 1: "dcp405plus" }, simOnly: true,
    beforeStart: viewConfig([
        "[history_view]\n\ttimePerDivision=3600\n\tdrawerIsOpen=1\n\tdrawerTab=0\n",
        "[history_scale2]\n\tunit=3\n\tdiv=0.02\n\toffset=0\n",
        "[history_scale3]\n\tunit=6\n\tdiv=0.005\n\toffset=0\n"
    ].join(""))
}, async bb3 => {
    await waitForGui(bb3);
    await outputOn(bb3);
    await sleep(500);
    await openHistory(bb3);
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        assert.deepEqual(await push.command("SUBS:DISP 20"), []);
        const checkEnd = async (text, left, right, top, bottom) => {
            await sleep(300);
            const image = await stableDisplayImage(push);
            const colors = new Set();
            for (let y = top; y < bottom; y++) {
                for (let x = left; x < right; x++) {
                    colors.add(image.pixel(x, y));
                }
            }
            assert.ok(colors.size > 1, `the end of ${text}`);
        };
        await checkEnd("0.02 A/div", 778, 787, 130, 136);
        await checkEnd("0.005 W/div", 778, 787, 186, 192);
        await touch(bb3, EVENTS_TAB);
        await checkEnd("DCP405+ #1", 661, 668, 82, 90);

        // a recording with negative values
        for (const command of [
            "X:UNIT SECOND", "X:RANG:MIN 0", "X:RANG:MAX 1", "X:STEP 0.1", "X:SCAL LIN",
            "Y1:UNIT AMPER", "Y1:RANG:MIN -1", "Y1:RANG:MAX 0"
        ]) {
            await bb3.write("SENS:DLOG:TRAC:" + command);
        }
        await bb3.write('INIT:DLOG:TRAC "/Recordings/negative.dlog"');
        for (let i = 0; i <= 10; i++) {
            await bb3.write(`SENS:DLOG:TRAC ${(-0.2817 + i * 0.0006).toFixed(4)}`);
        }
        await bb3.write("ABOR:DLOG");
        await sleep(1000);
        await touch(bb3, MEASURE_TAB);
        await touch(bb3, [100, 200]);
        await touch(bb3, [400, 200]);
        await checkEnd("-0.2799 \u2013 -0.2769 A", 778, 787, 258, 264);
    } finally {
        push.close();
    }
    assert.deepEqual(await bb3.errors(), []);
});

// The samples of the rule are 10 ms long.
test("history page: the line goes on to the samples out of the chart", {
    slots: { 1: "dcp405plus" }, simOnly: true,
    beforeStart: viewConfig("[history_view]\n\ttimePerDivision=0.05\n")
}, async bb3 => {
    await waitForGui(bb3);
    await outputOn(bb3);
    for (const command of [
        "OUTP OFF,(@101)", "VOLT:MODE FUNC", "VOLT:FUNC:SHAP TRI", "VOLT:FUNC:FREQ 5", "VOLT:FUNC:AMPL 10", "VOLT:FUNC:OFFS 6",
        "CURR:MODE FUNC", "CURR:FUNC:SHAP DC", "CURR:FUNC:AMPL 1", "TRIG:SOUR IMM", "OUTP ON,(@101)", "INIT"
    ]) {
        await bb3.write(command);
    }
    await sleep(3000);
    await openHistory(bb3);
    await sleep(1000);
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        assert.deepEqual(await push.command("SUBS:DISP 20"), []);
        for (const [step, taps] of [[0.002, 4], [0.0002, 3], ["1e-05", 4], ["5e-06", 1]]) {
            for (let i = 0; i < taps; i++) {
                await touch(bb3, ZOOM_IN);
            }
            await timePerDivision(bb3, step);
            await sleep(500);
            const image = await stableDisplayImage(push);
            // the yellow line of U, in the first lane
            const lineY = x => {
                for (let y = 26; y < 143; y++) {
                    const color = image.pixel(x, y);
                    if (color >> 16 > 100 && (color >> 8 & 0xFF) > 80 && (color & 0xFF) < 100) {
                        return y;
                    }
                }
                return NaN;
            };
            // from the left to the right edge, without a break
            const line = [0, 1, 2, ...Array.from({ length: 80 }, (_, i) => 150 + 7 * i), 797, 798, 799].map(lineY);
            assert.ok(!line.some(isNaN), `${step}: ${line}`);
        }

        // At 5 us per division a pixel is shorter than the resolution of the time: every step of the
        // encoder moves the cursor.
        await touch(bb3, [400, 200]);
        const cursorX = async () => {
            await sleep(300);
            const image = await stableDisplayImage(push);
            return Array.from({ length: 700 }, (_, x) => x).filter(x => [200, 220, 240].every(y => {
                const color = image.pixel(x, y);
                return (color & 0xFF) > 200 && color >> 16 < 120;
            }))[0];
        };
        let x = await cursorX();
        assertNear(x, 400, { abs: 4 });
        for (const direction of [1, 1, -1]) {
            await bb3.write(`SIMU:ENC ${direction}`);
            const newX = await cursorX();
            assert.ok((newX - x) * direction >= 1 && Math.abs(newX - x) <= 5, `${x} -> ${newX}`);
            x = newX;
        }
    } finally {
        push.close();
    }
    assert.deepEqual(await bb3.errors(), []);
});

// The samples of the rule are 0.3 s long, the ones of the power 1 s: they are here up to two seconds later.
test("history page: the line goes on to a sample that comes after the chart is stopped", {
    slots: { 1: "dcp405plus" }, simOnly: true,
    beforeStart: viewConfig("[history_view]\n\ttimePerDivision=0.05\n\tdrawerIsOpen=0\n")
}, async bb3 => {
    await waitForGui(bb3);
    await sleep(1500);
    const source = (await bb3.query("SENS:HIST:CAT?")).match(/"(DCP405[^"]*)"/)[1];
    await bb3.write(`SENS:HIST:RULE "${source}","output","u.mon,i.mon","",0.3,0,0,0,0`);
    await bb3.write(`SENS:HIST:RULE "${source}","slow","p.mon","",1,0,0,0,0`);
    await outputOn(bb3);
    await sleep(3000);
    await openHistory(bb3);
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        assert.deepEqual(await push.command("SUBS:DISP 20"), []);
        for (let i = 0; i < 4; i++) {
            await touch(bb3, LIVE);
            await sleep(3500);
            const image = await stableDisplayImage(push);
            // the yellow line of U and the green one of P, up to the right edge
            const isYellow = (red, green, blue) => red > 100 && green > 80 && blue < 100;
            const isGreen = (red, green, blue) => red < 170 && green > 100 && blue < 170;
            for (const [name, isLine, top, bottom] of [["U", isYellow, 26, 143], ["P", isGreen, 274, 390]]) {
                for (const x of [797, 798, 799]) {
                    const colors = Array.from({ length: bottom - top }, (_, y) => image.pixel(x, top + y));
                    assert.ok(colors.some(color => isLine(color >> 16, color >> 8 & 0xFF, color & 0xFF)), `${name} at ${x}, stop ${i}`);
                }
            }
            await touch(bb3, LIVE);
            await sleep(1000 + 130 * i);
        }
    } finally {
        push.close();
    }
    assert.deepEqual(await bb3.errors(), []);
});

// Two rules record the voltage, a pixel is 0.029 s. The samples of 0.05 s have the average of whole periods of the
// sine, a line; the ones of 1 s have the minimum and the maximum of the readings, a band.
test("history page: while it is followed only the samples of the faster rule are shown", {
    slots: { 1: "dcp405plus" }, simOnly: true,
    beforeStart: viewConfig("[history_view]\n\ttimePerDivision=2\n\tdrawerIsOpen=0\n")
}, async bb3 => {
    await waitForGui(bb3);
    await sleep(1500);
    const source = (await bb3.query("SENS:HIST:CAT?")).match(/"(DCP405[^"]*)"/)[1];
    await bb3.write(`SENS:HIST:RULE "${source}","output","u.mon,i.mon","",0.05,0,0,0,0`);
    await bb3.write(`SENS:HIST:RULE "${source}","slow","u.mon","",1,0,0,0,0`);
    await outputOn(bb3);
    for (const command of [
        "OUTP OFF,(@101)", "VOLT:MODE FUNC", "VOLT:FUNC:SHAP SIN", "VOLT:FUNC:FREQ 100", "VOLT:FUNC:AMPL 10", "VOLT:FUNC:OFFS 6",
        "CURR:MODE FUNC", "CURR:FUNC:SHAP DC", "CURR:FUNC:AMPL 1", "TRIG:SOUR IMM", "OUTP ON,(@101)", "INIT"
    ]) {
        await bb3.write(command);
    }
    await sleep(2000);
    await openHistory(bb3);
    await sleep(12000);
    // the chart stops
    await touch(bb3, LIVE);
    await sleep(1000);

    const end = Date.now() / 1000 - 2;
    const [, ...point] = (await bb3.query(`SENS:HIST:DATA? "${source}","u.mon",${end - 8},${end},1`)).split(",").map(Number);
    assert.ok(point[3] - point[2] > 8, `${point}`);

    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        assert.deepEqual(await push.command("SUBS:DISP 20"), []);
        const image = await stableDisplayImage(push);
        // the yellow pixels of a column in the lane of U
        const count = x => Array.from({ length: 117 }, (_, y) => image.pixel(x, 26 + y))
            .filter(color => (color >> 16) - (color & 0xFF) > 40 && (color >> 8 & 0xFF) - (color & 0xFF) > 25).length;
        // the last 11 s without the newest 2 s
        const counts = Array.from({ length: 360 }, (_, i) => count(360 + i));
        assert.ok(counts.every(n => n >= 1 && n < 10), `${counts}`);
    } finally {
        push.close();
    }
    assert.deepEqual(await bb3.errors(), []);
});

// The samples of a rule are in the same file before and after a pause.
test("history page: the line of the samples ends while the output is off", {
    slots: { 1: "dcp405plus" }, simOnly: true,
    beforeStart: viewConfig("[history_view]\n\ttimePerDivision=5\n")
}, async bb3 => {
    await waitForGui(bb3);
    await outputOn(bb3);
    await sleep(3000);
    await bb3.write("OUTP OFF,(@101)");
    // the rule of the module records 3 s after it and 3 s before the next time
    await sleep(14000);
    await outputOn(bb3);
    await sleep(3000);
    await openHistory(bb3);
    await sleep(1500);
    // the chart stops
    await drag(bb3, [300, 200], [260, 200]);
    const events = [...(await bb3.query("SENS:HIST:EVEN? 0,4000000000,1000")).matchAll(/([\d.]+),"DETAIL_(STARTED|STOPPED)"/g)];
    assert.deepEqual(events.map(event => event[2]), ["STARTED", "STOPPED", "STARTED"]);
    const [, stopped, started] = events.map(event => parseFloat(event[1]));
    assert.ok(started - stopped > 2, `${started - stopped} s`);
    const on = Math.max(...[...(await bb3.query("SENS:HIST:EVEN? 0,4000000000,1000")).matchAll(/([\d.]+),"OUTPUT_ON"/g)].map(event => parseFloat(event[1])));
    assertNear(started, on - 3, { abs: 0.2 });

    const { from, to } = await menuRange(bb3);
    await waitForNoToast(bb3);
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        assert.deepEqual(await push.command("SUBS:DISP 20"), []);
        const image = await stableDisplayImage(push);
        const LINE_Y = 20;
        const x = time => Math.round((time - from) / (to - from) * image.width);
        const color = image.pixel(x(started) + 20, LINE_Y);
        const isLine = position => image.pixel(position, LINE_Y) === color;
        assert.ok(isLine(x(stopped) - 6) && !isLine(x(stopped) + 6) && !isLine(x(started) - 6) && isLine(x(started) + 6));
        assert.ok(!isLine(x((stopped + started) / 2)));
    } finally {
        push.close();
    }
    assert.deepEqual(await bb3.errors(), []);
});

for (const { name, layout, button } of [
    { name: "column", layout: 0, button: SLOT_HISTORY[0] },
    { name: "row", layout: 2, button: [568, 112] },
    { name: "max", layout: 4, button: [742, 84] }
]) {
    test(`history button: in the ${name} view also before the output was on`, {
        slots: { 1: "dcp405plus" }, simOnly: true,
        beforeStart: showAllOnMainPage(`layout=${layout}`)
    }, async bb3 => {
        await waitForGui(bb3);
        const mainPage = await activePage(bb3);
        await touch(bb3, button);
        await waitForPage(bb3, page => page === PAGE.HISTORY, "the history page");
        await touch(bb3, BACK);
        await waitForPage(bb3, page => page === mainPage, "the main page");
        assert.equal(await bb3.query("OUTP? (@101)"), "0");
        assert.deepEqual(await bb3.errors(), []);
    });
}

// In a frame of the zoom the page is smaller than the display and is drawn over the main page: the
// left edge is as on the main page, not moved and not mixed with the page, where the bar is it is not.
test("history page: from a slot view it zooms in, and out when it is closed", {
    slots: { 1: "dcp405plus" }, simOnly: true,
    beforeStart: viewConfig("[display]\n\tanimationsDuration=1\n")
}, async bb3 => {
    await waitForGui(bb3);
    const mainPage = await activePage(bb3);

    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        assert.deepEqual(await push.command("SUBS:DISP 60"), []);
        const image = await stableDisplayImage(push);
        const isSame = (a, b, [x1, y1, x2, y2]) => {
            for (let y = y1; y < y2; y++) {
                for (let x = x1; x < x2; x++) {
                    if (a.pixel(x, y) !== b.pixel(x, y)) {
                        return false;
                    }
                }
            }
            return true;
        };
        const LEFT_EDGE = [8, 80, 30, 340];
        const NOW_BUTTON = [620, 440, 660, 460];
        const main = image.clone();
        for (const [point, page, what] of [[SLOT_HISTORY[0], PAGE.HISTORY, "opened"], [BACK, mainPage, "closed"]]) {
            const from = push.frames.length;
            await touch(bb3, point);
            await waitForPage(bb3, activePageId => activePageId === page, what);
            await sleep(1800);
            let zoomed = 0;
            for (const frame of push.displayFrames(from)) {
                image.apply(frame);
                if (isSame(image, main, LEFT_EDGE) && !isSame(image, main, NOW_BUTTON)) {
                    zoomed++;
                }
            }
            assert.ok(zoomed > 0, `${what}: no frame of the zoom`);
        }
        assert.ok(isSame(image, main, LEFT_EDGE) && isSame(image, main, NOW_BUTTON));
    } finally {
        push.close();
    }
    assert.deepEqual(await bb3.errors(), []);
});
