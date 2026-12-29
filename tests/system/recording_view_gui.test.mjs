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

// Every recording and every DLOG file is shown the way it was shown the last time, also after a
// restart: the time, the traces, the drawer, and what the analysis page shows of it
// (src/bb3/history/saved_view.h). The pictures of the display are compared.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { AXIS_MODE, MAINS_WAVEFORM, WAVEFORM, makeWaveform } from "../lib/dlog.mjs";
import {
    KEYPAD, KEYPAD_OK, MENU_RECORDINGS, PAGE, activePage, drag, enterOnKeypad, openHistory, openMainMenu, pinch, touch, waitForPage
} from "../lib/gui.mjs";
import { afterRestart, recordingView, withPictures } from "../lib/saved_view.mjs";

// display coordinates: the bar of the history page
const BACK = [32, 452];
const ZOOM_IN = [567, 452];
const MENU = [712, 452];
const DRAWER = [770, 452];
// the drawer: the tabs, a trace, the buttons below the traces
const MEASURE_TAB = [749, 24];
const TRACES_TAB = [565, 24];
const trace = i => [600, 76 + 56 * i];
const FIT = [726, 330];
const AUTO_SCALE = [594, 390];
const OVERLAY = [726, 390];
// the page of a trace: per division, the lowest value, a color, Close
const TRACE_PER_DIVISION = [240, 198];
const TRACE_LOWEST_VALUE = [240, 249];
const traceColor = i => [426 + 61 * (i % 5), 95 + 51 * Math.floor(i / 5)];
const TRACE_CLOSE = [692, 42];
// the page Recordings
const recordingRow = i => [300, 47 + 81 * i];
// the menu of a recording, of a file
const RECORDING_ANALYSIS = [318, 156];
const FILE_ANALYSIS = [318, 266];
// the analysis page: the bar, the drawer
const HARMONICS = [307, 452];
const SPECTRUM = [192, 452];
const ANALYSIS_ZOOM_IN = [450, 452];
const SETUP_TAB = [730, 24];
const CHOICES_BACK = [544, 72];
const setting = i => [650, 72 + 47 * i];
const choice = i => [650, 124 + 56 * i];
const TRACE = 0;
const THD = 4;

const slots = { 1: "dcp405plus" };

const isHistory = page => page === PAGE.HISTORY;

async function record(bb3, seconds) {
    for (const command of ["SENS:DLOG:CLE", 'SENS:DLOG:ITEM1 "U",(@101)', 'SENS:DLOG:ITEM2 "P",(@101)', "SENS:DLOG:PER 0.02", `SENS:DLOG:TIME ${seconds}`, "INIT:DLOG"]) {
        await bb3.write(command);
    }
    // count, then id, name, from, to, trigger, period, columns, size, state, file of each
    for (const end = Date.now() + 15000; Date.now() < end; await sleep(100)) {
        const [, id, , , , , , , , state] = (await bb3.query("SENS:HIST:REC:CAT?")).split(",");
        if (state?.replaceAll('"', "") === "DONE") {
            return Number(id);
        }
    }
    assert.fail("the recording is not done");
}

async function openRecording(bb3, row) {
    await openMainMenu(bb3);
    await touch(bb3, MENU_RECORDINGS);
    await waitForPage(bb3, page => page === PAGE.RECORDINGS, "the recordings");
    await touch(bb3, recordingRow(row));
    await waitForPage(bb3, isHistory, "the recording");
}

async function openFile(bb3, filePath) {
    await bb3.write(`DISP:DLOG "${filePath}"`);
    await waitForPage(bb3, isHistory, "the file");
}

async function openAnalysis(bb3, item) {
    await touch(bb3, MENU);
    await touch(bb3, item);
    await waitForPage(bb3, page => page === PAGE.ANALYSIS, "the analysis");
}

async function openNumber(bb3, field) {
    await touch(bb3, field);
    if (await activePage(bb3) !== PAGE.NUMERIC_KEYPAD) {
        // the first touch moved the focus
        await touch(bb3, field);
    }
    await waitForPage(bb3, page => page === PAGE.NUMERIC_KEYPAD, "the keypad");
}

async function setNumber(bb3, field, text) {
    await openNumber(bb3, field);
    await enterOnKeypad(bb3, text);
    await waitForPage(bb3, page => page === PAGE.HISTORY_TRACE, "the page of the trace");
}

// The values of a scale have no limits: the keypad has no keys min and max, and the lowest value can be negative.
test("view of a recording: the keypads of a scale", { slots, simOnly: true }, async bb3 => {
    const KEY_UNIT = [541, 224];
    const KEY_MAX = [541, 288];
    const KEY_MIN = [541, 352];
    const KEY_SIGN = [447, 352];
    const picture = async name => {
        if (process.env.BB3_TEST_PICTURES) {
            fs.writeFileSync(path.join(process.env.BB3_TEST_PICTURES, `${name}.jpg`), await bb3.screenshot());
        }
    };
    const id = await record(bb3, 1);
    await openRecording(bb3, 0);
    await touch(bb3, DRAWER);
    await touch(bb3, TRACES_TAB);
    await touch(bb3, trace(0));
    await waitForPage(bb3, page => page === PAGE.HISTORY_TRACE, "the page of U");
    await setNumber(bb3, TRACE_PER_DIVISION, "7");

    for (const [name, field] of [["per-division", TRACE_PER_DIVISION], ["lowest-value", TRACE_LOWEST_VALUE]]) {
        await openNumber(bb3, field);
        await picture(name);
        await touch(bb3, KEY_MAX);
        await touch(bb3, KEY_MIN);
        assert.equal(await activePage(bb3), PAGE.NUMERIC_KEYPAD, `${name}: no key min or max`);
        // a division of 0 is not taken
        await enterOnKeypad(bb3, "0");
        await waitForPage(bb3, page => page === PAGE.HISTORY_TRACE, "the page of the trace");
    }
    // in mV
    await openNumber(bb3, TRACE_PER_DIVISION);
    await touch(bb3, KEY_UNIT);
    await enterOnKeypad(bb3, "8000");
    await waitForPage(bb3, page => page === PAGE.HISTORY_TRACE, "the page of the trace");
    await openNumber(bb3, TRACE_LOWEST_VALUE);
    await touch(bb3, KEYPAD[3]);
    await touch(bb3, KEY_SIGN);
    await touch(bb3, KEYPAD_OK);
    await waitForPage(bb3, page => page === PAGE.HISTORY_TRACE, "the page of the trace");
    // in V, the unit of the negative value it starts with
    await openNumber(bb3, TRACE_LOWEST_VALUE);
    await touch(bb3, KEYPAD[5]);
    await touch(bb3, KEY_SIGN);
    await picture("lowest-value-negative");
    await touch(bb3, KEYPAD_OK);
    await waitForPage(bb3, page => page === PAGE.HISTORY_TRACE, "the page of the trace");
    await touch(bb3, TRACE_CLOSE);

    const view = await recordingView(bb3, id, view => Number(view["scale1.min"]) === -5);
    assertNear(Number(view["scale1.min"]), -5, { abs: 1e-3 });
    const divisions = (Number(view["scale1.max"]) + 5) / 8;
    assert.ok(divisions >= 2);
    assertNear(divisions, Math.round(divisions), { abs: 1e-3 });
    assert.deepEqual(await bb3.errors(), []);
});

test("view of a recording: the time, the traces, the drawer", { slots, simOnly: true }, async bb3 => {
    const first = await record(bb3, 3);
    const second = await record(bb3, 4);
    let firstPicture;
    let secondPicture;
    await withPictures(bb3, async picture => {
        // the second one: a part of it, two cursors, the drawer with Measure
        await openRecording(bb3, 0);
        const all = await picture();
        await touch(bb3, ZOOM_IN);
        await touch(bb3, ZOOM_IN);
        await drag(bb3, [500, 200], [300, 200], 600);
        await touch(bb3, [200, 200]);
        await touch(bb3, [400, 200]);
        await touch(bb3, DRAWER);
        await touch(bb3, MEASURE_TAB);
        // the traces: a scale and a color of U, one lane for all
        await touch(bb3, TRACES_TAB);
        await touch(bb3, trace(0));
        await waitForPage(bb3, page => page === PAGE.HISTORY_TRACE, "the page of U");
        await setNumber(bb3, TRACE_PER_DIVISION, "7");
        await setNumber(bb3, TRACE_LOWEST_VALUE, "3");
        await touch(bb3, traceColor(9));
        await touch(bb3, TRACE_CLOSE);
        await waitForPage(bb3, isHistory, "the recording again");
        await touch(bb3, OVERLAY);
        secondPicture = await picture();
        assert.ok(!secondPicture.equals(all));
        const view = await recordingView(bb3, second, view => view.overlay === "1");
        assert.equal(view.overlay, "1");
        assert.equal(view.drawerIsOpen, "1");
        assert.equal(view.position, "2");
        assert.equal(view["scale1.mode"], String(AXIS_MODE.FIXED));
        const [min, max] = [Number(view["scale1.min"]), Number(view["scale1.max"])];
        assertNear(min, 3, { abs: 1e-3 });
        // some divisions
        assertNear((max - min) / 7, Math.max(2, Math.round((max - min) / 7)), { abs: 1e-3 });

        // the first one: a color of P, each trace has its lane
        await touch(bb3, BACK);
        await waitForPage(bb3, page => page === PAGE.RECORDINGS, "the list");
        await touch(bb3, recordingRow(1));
        await waitForPage(bb3, isHistory, "the first recording");
        await touch(bb3, DRAWER);
        await touch(bb3, trace(1));
        await waitForPage(bb3, page => page === PAGE.HISTORY_TRACE, "the page of P");
        await touch(bb3, traceColor(4));
        await touch(bb3, TRACE_CLOSE);
        await waitForPage(bb3, isHistory, "the first recording again");
        await touch(bb3, AUTO_SCALE);
        await touch(bb3, MEASURE_TAB);
        firstPicture = await picture();
        assert.deepEqual(
            (({ overlay, drawerTab, "trace2.color": color }) => ({ overlay, drawerTab, color }))(await recordingView(bb3, first, view => view.drawerTab === "2")),
            { overlay: "0", drawerTab: "2", color: "4" }
        );
        assert.ok(!firstPicture.equals(secondPicture));

        // each of them is as it was, whatever the history shows
        await openHistory(bb3);
        await touch(bb3, ZOOM_IN);
        await openRecording(bb3, 0);
        assert.ok((await picture()).equals(secondPicture), "the second recording");
        await openRecording(bb3, 1);
        assert.ok((await picture()).equals(firstPicture), "the first recording");
    });
    assert.deepEqual(await bb3.errors(), []);

    await afterRestart(bb3, async again => {
        await withPictures(again, async picture => {
            await openRecording(again, 1);
            assert.ok((await picture()).equals(firstPicture), "the first recording after the restart");
            await openRecording(again, 0);
            assert.ok((await picture()).equals(secondPicture), "the second recording after the restart");
            // it is changed at the last moment
            await touch(again, FIT);
            await touch(again, DRAWER);
            secondPicture = await picture();
            await openRecording(again, 1);
            await openRecording(again, 0);
            assert.ok((await picture()).equals(secondPicture), "the second recording, changed");
        });
    });
});

test("view of a recording: two fingers zoom it, up to all of it", { slots, simOnly: true }, async bb3 => {
    const id = await record(bb3, 4);
    await openRecording(bb3, 0);
    const isPart = view => Number(view.span) > 0;

    // from all of it, the middle stays
    const zoom = await pinch(bb3, [[350, 200], [450, 200]], [[200, 200], [600, 200]]);
    const part = await recordingView(bb3, id, isPart);
    const span = Number(part.span);
    assert.ok(4 / span >= zoom.least * 0.98 && 4 / span <= zoom.most * 1.02, `${span} s, ${JSON.stringify(zoom)}`);
    const middle = Number(part.start) + span / 2;
    // with both the fingers moved to the left: later
    await pinch(bb3, [[500, 100], [600, 300]], [[300, 100], [400, 300]]);
    const moved = await recordingView(bb3, id, view => Number(view.start) > Number(part.start) + span / 8);
    assertNear(Number(moved.span), span, { rel: 0.1 });
    assertNear(Number(moved.start) + Number(moved.span) / 2 - middle, span / 4, { abs: span / 20 });

    // all of it again
    await pinch(bb3, [[50, 200], [750, 200]], [[380, 200], [420, 200]]);
    const all = await recordingView(bb3, id, view => !isPart(view));
    assert.ok(!isPart(all), JSON.stringify(all));
    assert.deepEqual(await bb3.errors(), []);
});

test("view of a recording: the analysis", { slots, simOnly: true }, async bb3 => {
    await record(bb3, 2);
    await record(bb3, 3);
    let firstPicture;
    let secondPicture;
    await withPictures(bb3, async picture => {
        await openRecording(bb3, 0);
        await openAnalysis(bb3, RECORDING_ANALYSIS);
        await touch(bb3, SETUP_TAB);
        await touch(bb3, setting(TRACE));
        await touch(bb3, choice(1));
        await touch(bb3, CHOICES_BACK);
        await touch(bb3, SPECTRUM);
        await touch(bb3, ANALYSIS_ZOOM_IN);
        await touch(bb3, ANALYSIS_ZOOM_IN);
        secondPicture = await picture();

        await openRecording(bb3, 1);
        await openAnalysis(bb3, RECORDING_ANALYSIS);
        await touch(bb3, HARMONICS);
        await touch(bb3, setting(THD));
        await touch(bb3, choice(1));
        await touch(bb3, CHOICES_BACK);
        firstPicture = await picture();
        assert.ok(!firstPicture.equals(secondPicture));

        await openRecording(bb3, 0);
        await openAnalysis(bb3, RECORDING_ANALYSIS);
        assert.ok((await picture()).equals(secondPicture), "the second recording");
    });
    assert.deepEqual(await bb3.errors(), []);

    await afterRestart(bb3, async again => {
        await withPictures(again, async picture => {
            await openRecording(again, 1);
            await openAnalysis(again, RECORDING_ANALYSIS);
            assert.ok((await picture()).equals(firstPicture), "the first recording after the restart");
            await openRecording(again, 0);
            await openAnalysis(again, RECORDING_ANALYSIS);
            assert.ok((await picture()).equals(secondPicture), "the second recording after the restart");
        });
    });
});

test("view of a DLOG file: the chart, the analysis", { slots, simOnly: true }, async bb3 => {
    const file = "/Recordings/first.dlog";
    fs.renameSync(path.join(bb3.sim.stateDir, "storage", await makeWaveform(bb3, WAVEFORM)), path.join(bb3.sim.stateDir, "storage", file));
    const other = await makeWaveform(bb3, MAINS_WAVEFORM);
    const pictures = {};
    await withPictures(bb3, async picture => {
        await openFile(bb3, file);
        await touch(bb3, ZOOM_IN);
        await touch(bb3, [300, 200]);
        pictures.chart = await picture();
        await openAnalysis(bb3, FILE_ANALYSIS);
        await touch(bb3, HARMONICS);
        // the harmonic is selected, the chart shows a half of them
        await touch(bb3, [150, 300]);
        await touch(bb3, ANALYSIS_ZOOM_IN);
        pictures.analysis = await picture();

        await openFile(bb3, other);
        await touch(bb3, DRAWER);
        await openAnalysis(bb3, FILE_ANALYSIS);
        await touch(bb3, SPECTRUM);
        assert.ok(!(await picture()).equals(pictures.analysis));

        await openFile(bb3, file);
        assert.ok((await picture()).equals(pictures.chart), "the chart");
        await openAnalysis(bb3, FILE_ANALYSIS);
        assert.ok((await picture()).equals(pictures.analysis), "the analysis");
    });
    assert.deepEqual(await bb3.errors(), []);

    await afterRestart(bb3, async again => {
        await withPictures(again, async picture => {
            await openMainMenu(again);
            await openFile(again, file);
            assert.ok((await picture()).equals(pictures.chart), "the chart after the restart");
            await openAnalysis(again, FILE_ANALYSIS);
            assert.ok((await picture()).equals(pictures.analysis), "the analysis after the restart");
        });
    });
});
