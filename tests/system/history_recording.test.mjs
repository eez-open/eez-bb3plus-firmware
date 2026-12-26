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

// A recording on the history page (src/bb3/history/history_view.h, recording_source.h): the
// page opens when a recording starts and ends, but not over the page of a script, the file of
// a recording is shown again, its horizontal axis is not always the time, and it is uploaded
// to the connected computer.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";
import { fileURLToPath } from "node:url";

import { test } from "../lib/bb3test.mjs";
import { ROW_TYPE_INTERVAL, ROW_TYPE_POINT, readRecording } from "../lib/dlog.mjs";
import { PAGE, activePage, drag, enterOnKeypad, openMainMenu, touch, waitForGui, waitForPage } from "../lib/gui.mjs";
import { PushClient, stableDisplayImage } from "../lib/push.mjs";

const DEMO_RES = path.join(path.dirname(fileURLToPath(import.meta.url)), "..", "scripts", "demo-script", "demo-script.res");

// display coordinates: the bar
const BACK = [32, 452];
const START = [230, 452];
const STOP = [347, 452];
const ZOOM_IN = [567, 452];
const MENU = [712, 452];
// off the texts of the fields
const START_FIELD = [202, 480 - 12];
const TIME_PER_DIVISION_FIELD = [398, 480 - 12];
// the menu of a recording
const UPLOAD_FILE = [604, 324];
// a row of the chart without a text
const CHART_ROW = 300;

const RECORDING = "/Recordings/test.dlog";

const isHistory = page => page === PAGE.HISTORY;
const recordingPath = bb3 => path.join(bb3.sim.stateDir, "storage", RECORDING);
// the bit "DLog is active" of the operation status
const isRecording = async bb3 => ((await bb3.queryInt("STAT:OPER:COND?")) & (1 << 10)) !== 0;

async function record(bb3) {
    for (const command of ['SENS:DLOG:ITEM1 "U",(@101)', 'SENS:DLOG:ITEM2 "I",(@101)', "SENS:DLOG:PER 0.02", `INIT:DLOG "${RECORDING}"`]) {
        await bb3.write(command);
    }
}

// a recording as a script makes it: three columns over the horizontal axis
async function recordTraces(bb3, { unit, scale, min, max, count, getValues }) {
    const step = (max - min) / (count - 1);
    for (const command of [
        `X:UNIT ${unit}`, `X:RANG:MIN ${min}`, `X:RANG:MAX ${max}`, `X:STEP ${step}`, `X:SCAL ${scale}`, 'X:LAB "Axis"',
        "Y:UNIT AMPER", "Y:RANG:MIN 0", "Y:RANG:MAX 1", `Y:SCAL ${scale}`, 'Y1:LAB "First"', 'Y2:LAB "Second"', 'Y3:LAB "Third"'
    ]) {
        await bb3.write("SENS:DLOG:TRAC:" + command);
    }
    await bb3.write(`INIT:DLOG:TRAC "${RECORDING}"`);
    for (let i = 0; i < count; i++) {
        await bb3.write("SENS:DLOG:TRAC " + getValues(min + i * step).map(value => value.toPrecision(6)).join());
    }
    await bb3.write("ABOR:DLOG");
}

function countInRow(image, y, color) {
    let count = 0;
    for (let x = 0; x < image.width; x++) {
        count += image.pixel(x, y) === color ? 1 : 0;
    }
    return count;
}

test("recording page: opens when a recording starts, Stop, Back, the file with DISPlay:DLOG", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    await openMainMenu(bb3);
    await record(bb3);
    await waitForPage(bb3, isHistory, "a recording started");
    await sleep(1500);
    // the horizontal axis can be moved and zoomed while it records
    await touch(bb3, ZOOM_IN);
    await drag(bb3, [300, 200], [500, 200]);
    assert.ok(await isRecording(bb3));

    // left while it records: the page opens again at the end
    await touch(bb3, BACK);
    assert.notEqual(await activePage(bb3), PAGE.HISTORY);
    await bb3.write("ABOR:DLOG");
    await waitForPage(bb3, isHistory, "the recording ended");

    // Stop of the page: it stays, with the recording from its file
    await record(bb3);
    await sleep(1500);
    await touch(bb3, STOP);
    assert.ok(!(await isRecording(bb3)));
    assert.equal(await activePage(bb3), PAGE.HISTORY);
    const recording = readRecording(recordingPath(bb3));
    assert.equal(recording.columns.length, 2);
    assert.equal(recording.rowType, ROW_TYPE_INTERVAL);
    assert.ok(recording.rows.length >= 50, `${recording.rows.length} rows`);

    await openMainMenu(bb3);
    await bb3.write(`DISP:DLOG "${RECORDING}"`);
    await waitForPage(bb3, isHistory, "DISPlay:DLOG with a file");
    await openMainMenu(bb3);
    await bb3.write("DISP:DLOG");
    await waitForPage(bb3, isHistory, "DISPlay:DLOG");
    await openMainMenu(bb3);
    await bb3.expectError('DISP:DLOG "/Recordings/nothing.dlog"', 310);
    assert.equal(await activePage(bb3), PAGE.MAIN_MENU);
    assert.deepEqual(await bb3.errors(), []);
});

test("recording page: the fields and the cursor with the focus are in the focus color", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    await openMainMenu(bb3);
    await record(bb3);
    await sleep(2000);
    await bb3.write("ABOR:DLOG");
    await waitForPage(bb3, isHistory, "the recording");

    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    await push.command("SUBS:DISP 30");
    // Start is the first field: it has the focus when the page opens
    let image = await stableDisplayImage(push);
    const focus = image.pixel(...START_FIELD);
    const field = image.pixel(...TIME_PER_DIVISION_FIELD);
    assert.notEqual(focus, field);
    assert.equal(countInRow(image, CHART_ROW, focus), 0);

    // a tap on the chart: the cursor, with the focus
    await touch(bb3, [400, 200]);
    image = await stableDisplayImage(push);
    assert.equal(image.pixel(...START_FIELD), field);
    assert.equal(countInRow(image, CHART_ROW, focus), 2, "the line of the cursor");
    // the encoder moves it
    const getCursorX = () => Array.from({ length: image.width }, (_, x) => x).find(x => image.pixel(x, CHART_ROW) === focus);
    const x = getCursorX();
    await bb3.write("SIMU:ENC 5");
    await sleep(500);
    image = await stableDisplayImage(push);
    assert.ok(getCursorX() > x, `${getCursorX()} after ${x}`);

    push.close();
    assert.deepEqual(await bb3.errors(), []);
});

test("recording page: axes that are not the time, linear and logarithmic, and Upload file", { slots: {}, simOnly: true }, async bb3 => {
    await openMainMenu(bb3);
    await recordTraces(bb3, {
        unit: "VOLT", scale: "LIN", min: 0, max: 10, count: 51,
        getValues: x => [0.2, 0.5, 0.9].map(value => value * Math.tanh(x))
    });
    await waitForPage(bb3, isHistory, "the recording");
    assert.equal(readRecording(recordingPath(bb3)).rowType, ROW_TYPE_POINT);
    // the start on the keypad, it has the focus
    await touch(bb3, ZOOM_IN);
    await touch(bb3, START);
    await waitForPage(bb3, page => page !== PAGE.HISTORY, "the keypad");
    await enterOnKeypad(bb3, "2");
    await waitForPage(bb3, isHistory, "the start is entered");

    await touch(bb3, MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_FILE_MENU, "the menu");
    await touch(bb3, UPLOAD_FILE);
    const uploaded = await bb3.readBlock();
    assert.deepEqual(uploaded, fs.readFileSync(recordingPath(bb3)));
    await waitForPage(bb3, isHistory, "after the upload");

    await recordTraces(bb3, {
        unit: "HERTZ", scale: "LOG", min: 0, max: 5, count: 51,
        getValues: x => [1, 0.1, 0].map(value => value / Math.hypot(1, 10 ** x / 1000))
    });
    await touch(bb3, [400, 200]);
    await touch(bb3, ZOOM_IN);
    await drag(bb3, [600, 200], [200, 200]);
    assert.equal(await activePage(bb3), PAGE.HISTORY);
    assert.deepEqual(await bb3.errors(), []);
});

test("recording page: the page of a script stays when a recording starts and ends", {
    slots: { 1: "dcp405plus" }, simOnly: true,
    beforeStart: stateDir => {
        const scripts = path.join(stateDir, "storage", "Scripts");
        fs.mkdirSync(scripts, { recursive: true });
        fs.copyFileSync(DEMO_RES, path.join(scripts, "demo-script.res"));
        fs.writeFileSync(path.join(scripts, "page.py"), 'import bb3\nui = bb3.gui.open("demo-script.res")\nbb3.run()\n');
    }
}, async bb3 => {
    await waitForGui(bb3);
    const mainPage = await activePage(bb3);
    await bb3.write('SCR:RUN "/Scripts/page.py"');
    const scriptPage = await waitForPage(bb3, page => page !== mainPage, "the page of the script");
    await record(bb3);
    await sleep(1500);
    assert.equal(await activePage(bb3), scriptPage);

    // the script shows the recording: at its end the page of the script is back
    await bb3.write("DISP:DLOG");
    await waitForPage(bb3, isHistory, "DISPlay:DLOG");
    await bb3.write("ABOR:DLOG");
    await waitForPage(bb3, page => page === scriptPage, "the recording ended");
    assert.deepEqual(await bb3.errors(), []);
});
