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

// What the user changes while a DLOG file is shown is at the end of the file (src/bb3/dlog/dlog_edits.h): how it
// is shown, the measurements, the comment and the bookmarks. A file that was changed in EEZ Studio is shown the
// same way.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import {
    AXIS_MODE, EDIT_FIELD, MEASUREMENT, ROW_TYPE_INTERVAL, ROW_TYPE_POINT, ROW_TYPE_UNKNOWN, WAVEFORM, copyWithRowType, decodeEdits, makeWaveform,
    parseEditFields, readEditFields, readEdits, readRecording, writeEditFields
} from "../lib/dlog.mjs";
import { MENU_RECORDINGS, PAGE, openMainMenu, touch, waitForPage } from "../lib/gui.mjs";
import { PushClient, stableDisplayImage } from "../lib/push.mjs";
import { fileEdits, recordingView } from "../lib/saved_view.mjs";

// display coordinates: the bar of the history page
const ZOOM_IN = [567, 452];
const MENU = [712, 452];
const DRAWER = [770, 452];
// the menu of a file
const FILE_ANALYSIS = [318, 266];
const FILE_ADD_BOOKMARK = [318, 322];
const FILE_CHANGE_COMMENT = [626, 266];
// the drawer: the tabs, a trace, the first event and its menu
const TRACES_TAB = [565, 24];
const EVENTS_TAB = [656, 24];
const MEASURE_TAB = [749, 24];
const trace = i => [600, 76 + 56 * i];
const OVERLAY = [726, 390];
const FIRST_EVENT_MENU = [772, 62];
const BOOKMARK_CHANGE_TEXT = [600, 318];
const BOOKMARK_DELETE = [600, 374];
// the page of a trace
const SCALE = [290, 96];
const SCALE_FIXED = [290, 326];
const VALUE_CURSORS = [350, 313];
const MEASURED = [240, 364];
const OTHER_COLOR = [550, 360];
const TRACE_CLOSE = [692, 42];
// the page Measurements: by the column and the row
const measurement = (column, row) => [40 + 256 * column, 32 + 60 * row];
const MEASUREMENTS_BACK = [32, 452];
// the text keypad
const TEXT_KEYS = { 0: [700, 150], 8: [567, 150], a: [98, 279], c: [232, 343] };
const TEXT_BACKSPACE = [112, 407];
const TEXT_OK = [678, 407];
// the drawer of the analysis page
const ANALYSIS_DRAWER = [770, 452];

const GREEN = 0x00C800;

const SCPI_ERROR_ILLEGAL_PARAMETER_VALUE = -224;

const slots = { 1: "dcp405plus" };

const isHistory = page => page === PAGE.HISTORY;
const isTrace = page => page === PAGE.HISTORY_TRACE;

const realPath = (bb3, file) => path.join(bb3.sim.stateDir, "storage", file);

async function openFile(bb3, file) {
    await bb3.write(`DISP:DLOG "${file}"`);
    await waitForPage(bb3, isHistory, "the file");
    await sleep(500);
}

async function enterText(bb3, text, numDeleted = 0) {
    await waitForPage(bb3, page => !isHistory(page) && !isTrace(page) && page !== PAGE.HISTORY_FILE_MENU, "the keypad");
    for (let i = 0; i < numDeleted; i++) {
        await touch(bb3, TEXT_BACKSPACE);
    }
    for (const key of text) {
        await touch(bb3, TEXT_KEYS[key]);
    }
    await touch(bb3, TEXT_OK);
}

async function chooseInMenu(bb3, item) {
    await touch(bb3, MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_FILE_MENU, "the menu");
    await touch(bb3, item);
}

test("edits of a DLOG file: what is changed on the display is in the file", { slots, simOnly: true }, async bb3 => {
    const file = await makeWaveform(bb3, WAVEFORM);
    const original = fs.readFileSync(realPath(bb3, file));
    const { mtimeMs } = fs.statSync(realPath(bb3, file));
    await openFile(bb3, file);
    await sleep(2500);
    assert.ok(fs.readFileSync(realPath(bb3, file)).equals(original), "opening it doesn't change it");

    // a part of the time, A and B, the values of I
    await touch(bb3, DRAWER);
    await touch(bb3, ZOOM_IN);
    await touch(bb3, MEASURE_TAB);
    await touch(bb3, [130, 200]);
    await touch(bb3, [390, 200]);
    await touch(bb3, TRACES_TAB);
    await touch(bb3, trace(1));
    await waitForPage(bb3, isTrace, "the page of I");
    await touch(bb3, VALUE_CURSORS);
    await touch(bb3, SCALE);
    await touch(bb3, SCALE_FIXED);
    await touch(bb3, OTHER_COLOR);
    await enterText(bb3, "00c800", 6);
    await waitForPage(bb3, isTrace, "the page of I after the color");
    await touch(bb3, MEASURED);
    await waitForPage(bb3, page => page === PAGE.HISTORY_MEASUREMENTS, "the measurements");
    // not Mean, RMS
    await touch(bb3, measurement(0, 0));
    await touch(bb3, measurement(1, 0));
    await touch(bb3, MEASUREMENTS_BACK);
    await waitForPage(bb3, isTrace, "the page of I again");
    await touch(bb3, TRACE_CLOSE);
    await waitForPage(bb3, isHistory, "the file again");
    await touch(bb3, OVERLAY);
    await touch(bb3, MEASURE_TAB);

    // at the cursor B
    await chooseInMenu(bb3, FILE_ADD_BOOKMARK);
    await enterText(bb3, "a");
    await waitForPage(bb3, isHistory, "the file with the bookmark");
    await chooseInMenu(bb3, FILE_CHANGE_COMMENT);
    await enterText(bb3, "ac");
    await waitForPage(bb3, isHistory, "the file with the comment");

    const isDone = edits => edits.comment?.endsWith("ac") && edits.bookmarks?.length === 1 && edits.drawer?.tab === 2;
    let edits = await fileEdits(bb3, file, isDone);
    assert.ok(isDone(edits), JSON.stringify(edits));
    const [a, b] = edits.markers.x;
    assertNear(b - a, edits.xSpan / 2, { rel: 0.02 });
    assert.ok(edits.xSpan < WAVEFORM.numRows * WAVEFORM.period * 0.9, `${edits.xSpan}`);
    assert.deepEqual([edits.markers.isXShown, edits.markers.isYShown, edits.markers.column], [true, true, 2]);
    assert.ok(edits.markers.y[0] < edits.markers.y[1]);
    assert.deepEqual([edits.lanes, edits.measureMarkers, edits.drawer.isOpen], [false, true, true]);
    assert.equal(edits.columns[2].color.toUpperCase(), "#00C800");
    assert.equal(edits.columns[2].measurements, MEASUREMENT.RMS | MEASUREMENT.MIN | MEASUREMENT.MAX | MEASUREMENT.INTEGRAL);
    // the ones that are shown if nothing is chosen
    assert.equal(edits.columns[1].measurements, MEASUREMENT.MEAN | MEASUREMENT.MIN | MEASUREMENT.MAX);
    assert.deepEqual(Object.values(edits.axes).map(axis => axis.mode).sort(), [AXIS_MODE.AUTO, AXIS_MODE.FIXED]);
    assert.equal(edits.bookmarks[0].text, "a");
    // the row whose values the cursor shows
    assert.equal(edits.bookmarks[0].row, Math.floor(b / Math.fround(WAVEFORM.period) + 1e-6));

    // the rest of the file and its time are as they were
    const changed = fs.readFileSync(realPath(bb3, file));
    assert.ok(changed.subarray(0, original.length).equals(original), "the header and the rows");
    assertNear(fs.statSync(realPath(bb3, file)).mtimeMs, mtimeMs, { abs: 1 });

    // the bookmark is changed, then deleted
    await touch(bb3, EVENTS_TAB);
    await touch(bb3, FIRST_EVENT_MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_BOOKMARK_MENU, "the menu of the bookmark");
    await touch(bb3, BOOKMARK_CHANGE_TEXT);
    await enterText(bb3, "c");
    edits = await fileEdits(bb3, file, edits => edits.bookmarks[0]?.text === "ac");
    assert.deepEqual(edits.bookmarks.map(bookmark => bookmark.text), ["ac"]);
    await waitForPage(bb3, isHistory, "the events");
    await sleep(500);
    await touch(bb3, FIRST_EVENT_MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_BOOKMARK_MENU, "the menu of the bookmark again");
    await touch(bb3, BOOKMARK_DELETE);
    edits = await fileEdits(bb3, file, edits => edits.bookmarks.length === 0);
    assert.deepEqual(edits.bookmarks, []);
    assert.deepEqual(await bb3.errors(), []);
});

test("edits of a DLOG file: a file changed in EEZ Studio", { slots, simOnly: true }, async bb3 => {
    const number = (method, size) => value => {
        const buffer = Buffer.alloc(size);
        buffer[method](value);
        return buffer;
    };
    const [u8, u16, u32] = [number("writeUInt8", 1), number("writeUInt16LE", 2), number("writeUInt32LE", 4)];
    const [f32, f64] = [number("writeFloatLE", 4), number("writeDoubleLE", 8)];
    const field = (id, ...parts) => [id, Buffer.concat(parts)];
    const UNKNOWN_FIELD = 200;
    const WITH_ZERO = 4;
    const RIGHT_SIDE = 8;
    const LANES_AND_OPTIONS = 2 | 8;
    const fields = [
        field(EDIT_FIELD.COMMENT, Buffer.from("of Studio")),
        field(EDIT_FIELD.BOOKMARKS_SIZE, u32(1)),
        field(EDIT_FIELD.EDIT_BOOKMARK, u32(1000), Buffer.from("peak")),
        field(EDIT_FIELD.Y_HIDDEN, u8(1), u8(1)),
        field(EDIT_FIELD.Y_CUSTOM_COLOR, u8(2), Buffer.from("#00C800")),
        field(EDIT_FIELD.Y_MEASUREMENTS, u8(2), u32(MEASUREMENT.RMS)),
        // the readout is of Studio only
        field(EDIT_FIELD.VIEW_OPTIONS, u8(LANES_AND_OPTIONS), u8(40)),
        field(EDIT_FIELD.VIEW_Y_AXIS, u8(3), u8(AXIS_MODE.FIXED | WITH_ZERO | RIGHT_SIDE), f64(-2.5), f64(2.5)),
        field(EDIT_FIELD.MARKERS, u8(1 | 4 | 8), u16(0), f64(1), f64(2), f64(NaN), f64(NaN), u8(1)),
        // the harmonics of I, synchronous
        field(EDIT_FIELD.SPECTRUM, u8(1 | 2 | 16), Buffer.from([0, 1, 0, 0, 0]), u16(2), u16(0), u16(9), f32(0.4), f64(0), f64(0), f64(0)),
        field(UNKNOWN_FIELD, Buffer.from("later"))
    ];
    const file = await makeWaveform(bb3, WAVEFORM);
    writeEditFields(realPath(bb3, file), fields);

    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    await push.command("SUBS:DISP 30");
    await openFile(bb3, file);
    // only I, in its color, in the middle half of the lane
    let image = await stableDisplayImage(push);
    const rows = Array.from({ length: 340 }, (_, i) => 50 + i).filter(y => Array.from({ length: 200 }, (_, x) => 150 + x).some(x => image.pixel(x, y) === GREEN));
    assert.ok(rows.length > 20, `${rows.length}`);
    assertNear((rows[0] + rows.at(-1)) / 2, 210, { abs: 20 });

    // the harmonics are shown at once
    await chooseInMenu(bb3, FILE_ANALYSIS);
    await waitForPage(bb3, page => page === PAGE.ANALYSIS, "the analysis");
    image = await stableDisplayImage(push);
    // H3 of 9 in dB, beside the drawer
    const x = Math.round((3 - 0.5) / 9 * 520);
    const count = Array.from({ length: 360 }, (_, i) => 48 + i).filter(y => image.pixel(x, y) === GREEN).length;
    assert.ok(count > 200, `H3 ${count}`);
    push.close();

    // one change, the rest stays
    await touch(bb3, ANALYSIS_DRAWER);
    const edits = await fileEdits(bb3, file, edits => edits.drawer);
    assert.ok(edits.drawer);
    const written = readEditFields(fs.readFileSync(realPath(bb3, file)));
    const same = [
        EDIT_FIELD.COMMENT, EDIT_FIELD.BOOKMARKS_SIZE, EDIT_FIELD.EDIT_BOOKMARK, EDIT_FIELD.Y_HIDDEN, EDIT_FIELD.Y_CUSTOM_COLOR,
        EDIT_FIELD.Y_MEASUREMENTS, EDIT_FIELD.VIEW_OPTIONS, EDIT_FIELD.MARKERS, EDIT_FIELD.SPECTRUM, UNKNOWN_FIELD
    ];
    const toText = list => list.filter(([id]) => same.includes(id)).map(([id, value]) => `${id} ${value.toString("hex")}`).sort();
    // (the flag of the markers that measure is set: it was not in the file)
    assert.deepEqual(toText(written).filter(text => !text.startsWith(`${EDIT_FIELD.VIEW_OPTIONS} `)), toText(fields).filter(text => !text.startsWith(`${EDIT_FIELD.VIEW_OPTIONS} `)));
    const options = written.find(([id]) => id === EDIT_FIELD.VIEW_OPTIONS)[1];
    assert.deepEqual([options[0] & LANES_AND_OPTIONS, options[1]], [LANES_AND_OPTIONS, 40]);
    const axis = written.find(([id, value]) => id === EDIT_FIELD.VIEW_Y_AXIS && value[0] === 3)[1];
    assert.ok(axis.equals(fields.find(([id]) => id === EDIT_FIELD.VIEW_Y_AXIS)[1]));
    assert.deepEqual(await bb3.errors(), []);
});

test("rows of a DLOG file: points, intervals and a file that doesn't say it", { slots, simOnly: true }, async bb3 => {
    const PLOT_WIDTH = 520;
    const NUM_ROWS = 11;
    // U is the number of the row, I is 0
    const file = realPath(bb3, await makeWaveform(bb3, { frequency: 1 / (2 * Math.PI), period: 1, numRows: NUM_ROWS, getValues: time => [time, 0] }));
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    await push.command("SUBS:DISP 30");
    for (const [name, rowType, isPoints] of [["points", ROW_TYPE_POINT, true], ["intervals", ROW_TYPE_INTERVAL, false], ["unknown", ROW_TYPE_UNKNOWN, false]]) {
        const newFile = `/Recordings/${name}.dlog`;
        copyWithRowType(file, realPath(bb3, newFile), rowType);
        // only U, in a color nothing else has, with the tab Measure
        writeEditFields(realPath(bb3, newFile), [
            [EDIT_FIELD.Y_HIDDEN, Buffer.from([2, 1])],
            [EDIT_FIELD.Y_CUSTOM_COLOR, Buffer.concat([Buffer.from([1]), Buffer.from("#00C800")])],
            [EDIT_FIELD.VIEW_DRAWER, Buffer.from([1 | 2 << 1])]
        ]);
        await openFile(bb3, newFile);

        // the first row: a point is at the start, the value of an interval in its middle
        const image = await stableDisplayImage(push);
        const isDrawn = x => Array.from({ length: 330 }, (_, i) => 60 + i).some(y => image.pixel(x, y) === GREEN);
        const first = Array.from({ length: PLOT_WIDTH }, (_, x) => x).find(isDrawn);
        assertNear(first, isPoints ? 0 : 0.5 / NUM_ROWS * PLOT_WIDTH, { abs: 4 });

        // a bookmark is at the row whose value the cursor B shows: the nearest point, the interval the cursor is in;
        // here it is in the second half of a step in both
        await touch(bb3, [130, 200]);
        await touch(bb3, [360, 200]);
        await chooseInMenu(bb3, FILE_ADD_BOOKMARK);
        await enterText(bb3, "a");
        await waitForPage(bb3, isHistory, "the file with the bookmark");
        const edits = await fileEdits(bb3, newFile, edits => edits.bookmarks?.length === 1 && edits.markers);
        const cursor = edits.markers.x[1];
        assertNear(cursor, 360 / PLOT_WIDTH * (isPoints ? NUM_ROWS - 1 : NUM_ROWS), { abs: 0.1 });
        assert.ok(cursor % 1 > 0.5, `${name}: ${cursor}`);
        assert.equal(edits.bookmarks[0].row, isPoints ? Math.round(cursor) : Math.floor(cursor), name);
    }
    push.close();
    assert.deepEqual(await bb3.errors(), []);
});

test("edits of a DLOG file: the view of a recording, over SCPI and in its files", { slots, simOnly: true }, async bb3 => {
    const waitForDone = async () => {
        for (const end = Date.now() + 15000; Date.now() < end; await sleep(100)) {
            const [, id, , , , , , , , state] = (await bb3.query("SENS:HIST:REC:CAT?")).split(",");
            if (state?.replaceAll('"', "") === "DONE") {
                return Number(id);
            }
        }
        assert.fail("the recording is not done");
    };
    for (const command of ["SENS:DLOG:CLE", 'SENS:DLOG:ITEM1 "U",(@101)', 'SENS:DLOG:ITEM2 "I",(@101)', "SENS:DLOG:PER 0.02", "SENS:DLOG:TIME 2"]) {
        await bb3.write(command);
    }
    await bb3.write("INIT:DLOG");
    const first = await waitForDone();
    const openRecording = async () => {
        await openMainMenu(bb3);
        await touch(bb3, MENU_RECORDINGS);
        await waitForPage(bb3, page => page === PAGE.RECORDINGS, "the recordings");
        await touch(bb3, [300, 47]);
        await waitForPage(bb3, isHistory, "the recording");
    };
    const getView = async id => decodeEdits(parseEditFields(await bb3.queryBlock(`SENS:HIST:REC:VIEW? ${id}`)));

    // only in the history
    await openRecording();
    await touch(bb3, DRAWER);
    await touch(bb3, trace(1));
    await waitForPage(bb3, isTrace, "the page of I");
    await touch(bb3, OTHER_COLOR);
    await enterText(bb3, "00c800", 6);
    await touch(bb3, TRACE_CLOSE);
    await waitForPage(bb3, isHistory, "the recording again");
    await touch(bb3, OVERLAY);
    await recordingView(bb3, first, view => view.overlay === "1");
    const check = view => assert.deepEqual([view.lanes, view.drawer.isOpen, view.columns[2].color.toUpperCase()], [false, true, "#00C800"]);
    check(await getView(first));
    // saved as a file it has the same
    await bb3.write(`SENS:HIST:REC:EXP ${first},"/Recordings/export.dlog"`);
    const exported = await fileEdits(bb3, "/Recordings/export.dlog", edits => edits.columns[2]?.color);
    check(exported);
    assert.equal(readRecording(realPath(bb3, "/Recordings/export.dlog")).rows.length, 100);

    // with a file: it has it too
    await bb3.write('INIT:DLOG "/Recordings/file.dlog"');
    await sleep(500);
    const second = await waitForDone();
    assert.notEqual(second, first);
    await waitForPage(bb3, isHistory, "the other recording");
    await sleep(500);
    await touch(bb3, ZOOM_IN);
    const inFile = await fileEdits(bb3, "/Recordings/file.dlog", edits => edits.xSpan > 0);
    assert.ok(inFile.xSpan > 0 && inFile.xSpan < 2, `${inFile.xSpan}`);
    assert.deepEqual(await getView(second), inFile);
    assert.deepEqual(readEdits(realPath(bb3, "/Recordings/file.dlog")), inFile);
    assert.equal(readRecording(realPath(bb3, "/Recordings/file.dlog")).rows.length, 100);

    assert.deepEqual(await bb3.errors(), []);
    await bb3.expectError(`SENS:HIST:REC:VIEW? ${second + 100}`, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
});
