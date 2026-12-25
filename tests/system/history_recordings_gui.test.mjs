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

// The recordings on the display: the list of the recordings with its buttons, the page Start recording,
// a recording that is open on the history page and its menu, and a part of the history saved as a recording
// (src/bb3/history/recordings_gui.cpp, src/bb3/dlog/dlog_record_gui.cpp).

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, configValue, test } from "../lib/bb3test.mjs";
import { readRecording } from "../lib/dlog.mjs";
import { MENU_RECORDINGS, MENU_START_RECORDING, PAGE, activePage, openMainMenu, touch, waitForNoToast, waitForPage, waitForToast } from "../lib/gui.mjs";

// display coordinates: the bar of the history page
const BACK = [32, 452];
const STOP = [348, 452];
const MENU = [712, 452];
const DRAWER = [770, 452];
const EVENTS_TAB = [656, 24];
// the page Recordings
const START_RECORDING = [694, 452];
const STOP_RECORDING = [694, 452];
const TRIGGER_RECORDING = [538, 452];
const recordingRow = i => [300, 47 + 81 * i];
// the page Start recording: Ch1 U and Ch1 P in the list, the rows
const ITEM_U = [200, 35];
const ITEM_P = [200, 175];
const NAME = [600, 40];
const TRIGGER = [600, 268];
const TRIGGER_MANUAL = [690, 246];
const SAVE_FILE = [750, 325];
const SAVE_FILE_BELOW_BEFORE = [750, 382];
const START = [510, 452];
// the menu of a recording
const SHOW_IN_HISTORY = [318, 268];
const ANALYSIS = [318, 212];
const SAVE_AS_DLOG = [626, 212];
const RENAME = [626, 324];
const DELETE = [626, 380];
// the menu of the history
const SAVE_AS_RECORDING = [626, 212];
// the text keypad
const KEY_A = [98, 294];
const KEYPAD_OK = [678, 422];
// the button of the toast, Yes of the question
const TOAST_BUTTON = [399, 160];
const YES = [576, 306];

const SCPI_ERROR_MASS_STORAGE_ERROR = -250;

const slots = { 1: "dcp405plus" };

const parse = answer => [...answer.matchAll(/"((?:[^"]|"")*)"|([^,]+)/g)].map(([, text, number]) => text ?? number);

async function getRecordings(bb3) {
    const [count, ...values] = parse(await bb3.query("SENS:HIST:REC:CAT?"));
    return Array.from({ length: Number(count) }, (_, i) => {
        const [id, name, from, to, trigger, period, columns, , state, file] = values.slice(10 * i, 10 * i + 10);
        return { id: Number(id), name, from: Number(from), to: Number(to), trigger: Number(trigger), period: Number(period), columns: Number(columns), state, file };
    });
}

async function waitForState(bb3, state) {
    for (const end = Date.now() + 10000; Date.now() < end; await sleep(100)) {
        const [recording] = await getRecordings(bb3);
        if (recording?.state === state) {
            return recording;
        }
    }
    assert.fail(`no recording is ${state}`);
}

async function record(bb3, seconds, name = "") {
    for (const command of ["SENS:DLOG:CLE", 'SENS:DLOG:ITEM1 "U",(@101)', 'SENS:DLOG:ITEM2 "P",(@101)', "SENS:DLOG:PER 0.02", `SENS:DLOG:TIME ${seconds}`, `SENS:DLOG:NAME "${name}"`, "INIT:DLOG"]) {
        await bb3.write(command);
    }
    return await waitForState(bb3, "DONE");
}

const waitForHistory = (bb3, what) => waitForPage(bb3, page => page === PAGE.HISTORY, what);
const waitForRecordings = (bb3, what) => waitForPage(bb3, page => page === PAGE.RECORDINGS, what);

async function openRecordings(bb3) {
    await openMainMenu(bb3);
    await touch(bb3, MENU_RECORDINGS);
    await waitForRecordings(bb3, "the recordings");
}

const waitForMainMenu = (bb3, what) => waitForPage(bb3, page => page === PAGE.MAIN_MENU, what);

async function chooseInMenu(bb3, page, item) {
    await touch(bb3, MENU);
    await waitForPage(bb3, id => id === page, "the menu");
    await touch(bb3, item);
}

async function enterA(bb3) {
    await waitForPage(bb3, page => page !== PAGE.HISTORY && page !== PAGE.DLOG_PARAMS, "the keypad");
    await touch(bb3, KEY_A);
    await touch(bb3, KEYPAD_OK);
}

test("recordings on the display: start, with a name, a file and a trigger", { slots, simOnly: true }, async bb3 => {
    await openRecordings(bb3);
    await touch(bb3, START_RECORDING);
    await waitForPage(bb3, page => page === PAGE.DLOG_PARAMS, "Start recording");
    await touch(bb3, ITEM_U);
    await touch(bb3, ITEM_P);
    await touch(bb3, NAME);
    await enterA(bb3);
    await waitForPage(bb3, page => page === PAGE.DLOG_PARAMS, "the name");
    // the file is off by default
    await touch(bb3, START);
    let recording = await waitForState(bb3, "RUNNING");
    assert.deepEqual([recording.name, recording.columns, recording.file], ["a", 2, ""]);
    await waitForHistory(bb3, "the running recording");
    await touch(bb3, STOP);
    recording = await waitForState(bb3, "DONE");
    await touch(bb3, BACK);
    await waitForRecordings(bb3, "the list");

    // the items stay, the name does not; the switch is remembered
    await touch(bb3, START_RECORDING);
    await touch(bb3, SAVE_FILE);
    await touch(bb3, TRIGGER);
    await touch(bb3, TRIGGER_MANUAL);
    await touch(bb3, START);
    recording = await waitForState(bb3, "ARMED");
    assert.equal(recording.name, "");
    assert.match(recording.file, /^\/Recordings\/.*\.dlog$/);
    assert.equal(await configValue(bb3, "dlog", "saveFile", "1"), "1");
    // the one that waits is stopped
    await waitForRecordings(bb3, "the list");
    await touch(bb3, recordingRow(0));
    await waitForHistory(bb3, "the one that waits");
    await touch(bb3, STOP);
    await sleep(500);
    assert.deepEqual((await getRecordings(bb3)).map(r => r.name), ["a"]);
    await touch(bb3, BACK);
    await waitForRecordings(bb3, "the list");

    // again, it is triggered
    await touch(bb3, START_RECORDING);
    await touch(bb3, SAVE_FILE_BELOW_BEFORE);
    await touch(bb3, START);
    recording = await waitForState(bb3, "ARMED");
    assert.equal(recording.file, "");
    await waitForRecordings(bb3, "the list");
    await touch(bb3, recordingRow(0));
    await waitForHistory(bb3, "the one that waits");
    // Back stays the list when it starts
    await bb3.write("TRIG:DLOG");
    await waitForState(bb3, "RUNNING");
    await sleep(500);
    await touch(bb3, STOP);
    await waitForState(bb3, "DONE");
    await touch(bb3, BACK);
    await waitForRecordings(bb3, "the list after the trigger");

    // also when another one starts
    await touch(bb3, recordingRow(1));
    await waitForHistory(bb3, "the first recording");
    await bb3.write("TRIG:DLOG:SOUR IMM");
    await bb3.write("INIT:DLOG");
    await waitForState(bb3, "RUNNING");
    await sleep(500);
    await touch(bb3, STOP);
    await waitForState(bb3, "DONE");
    await touch(bb3, BACK);
    await waitForRecordings(bb3, "the list after the start");
    await touch(bb3, BACK);
    await waitForMainMenu(bb3, "Back from the list");
    assert.deepEqual(await bb3.errors(), []);
});

test("recordings on the display: Stop recording and Trigger of the list", { slots, simOnly: true }, async bb3 => {
    for (const command of ['SENS:DLOG:ITEM1 "U",(@101)', "SENS:DLOG:PER 0.02", "SENS:DLOG:TIME 100", "TRIG:DLOG:SOUR MAN"]) {
        await bb3.write(command);
    }
    await openRecordings(bb3);
    // Trigger does nothing while no recording waits
    await touch(bb3, TRIGGER_RECORDING);
    assert.deepEqual(await getRecordings(bb3), []);

    await bb3.write("INIT:DLOG");
    await waitForState(bb3, "ARMED");
    await sleep(500);
    await waitForRecordings(bb3, "the list with the one that waits");
    await touch(bb3, STOP_RECORDING);
    assert.deepEqual(await getRecordings(bb3), []);

    await bb3.write("INIT:DLOG");
    await waitForState(bb3, "ARMED");
    await sleep(500);
    await touch(bb3, TRIGGER_RECORDING);
    await waitForState(bb3, "RUNNING");
    await waitForHistory(bb3, "the running recording");
    // it goes on when the list is shown
    await touch(bb3, BACK);
    await waitForRecordings(bb3, "the list with the one that runs");
    await waitForState(bb3, "RUNNING");
    await touch(bb3, STOP_RECORDING);
    await waitForState(bb3, "DONE");
    await waitForHistory(bb3, "the finished recording");
    await touch(bb3, BACK);
    await waitForRecordings(bb3, "the list");
    await touch(bb3, START_RECORDING);
    await waitForPage(bb3, page => page === PAGE.DLOG_PARAMS, "Start recording");
    assert.deepEqual(await bb3.errors(), []);
});

test("recordings on the display: Start recording of the main menu", { slots, simOnly: true }, async bb3 => {
    await openMainMenu(bb3);
    await touch(bb3, MENU_START_RECORDING);
    await waitForPage(bb3, page => page === PAGE.DLOG_PARAMS, "Start recording");
    await touch(bb3, BACK);
    await waitForMainMenu(bb3, "Back from Start recording");

    // the one that waits is started
    for (const command of ['SENS:DLOG:ITEM1 "U",(@101)', "SENS:DLOG:PER 0.02", "SENS:DLOG:TIME 100", "TRIG:DLOG:SOUR MAN", "INIT:DLOG"]) {
        await bb3.write(command);
    }
    await waitForState(bb3, "ARMED");
    await sleep(500);
    await touch(bb3, MENU_START_RECORDING);
    await waitForState(bb3, "RUNNING");
    await waitForHistory(bb3, "the running recording");
    // the one that runs is stopped
    await openMainMenu(bb3);
    await touch(bb3, MENU_START_RECORDING);
    await waitForState(bb3, "DONE");
    await waitForHistory(bb3, "the finished recording");
    await touch(bb3, BACK);
    await waitForMainMenu(bb3, "Back from the recording");
    await touch(bb3, MENU_START_RECORDING);
    await waitForPage(bb3, page => page === PAGE.DLOG_PARAMS, "Start recording again");
    assert.deepEqual(await bb3.errors(), []);
});

test("recordings on the display: the list, the menu, Back", { slots, simOnly: true }, async bb3 => {
    await record(bb3, 1, "first");
    const second = await record(bb3, 2);
    await openRecordings(bb3);
    // the newest is the first one
    await touch(bb3, recordingRow(0));
    await waitForHistory(bb3, "the second recording");
    await chooseInMenu(bb3, PAGE.HISTORY_RECORDING_MENU, RENAME);
    await enterA(bb3);
    await waitForHistory(bb3, "the new name");
    await sleep(300);
    assert.deepEqual((await getRecordings(bb3)).map(r => r.name), ["a", "first"]);

    await chooseInMenu(bb3, PAGE.HISTORY_RECORDING_MENU, SAVE_AS_DLOG);
    assert.equal(await waitForToast(bb3, "Saved as"), "Saved as /Recordings/a.dlog");
    const dlog = readRecording(path.join(bb3.sim.stateDir, "storage", "Recordings", "a.dlog"));
    assert.deepEqual([dlog.rows.length, dlog.columns.map(c => c.label)], [100, ["U", "P"]]);
    // the file, Back is the recording again
    await touch(bb3, TOAST_BUTTON);
    await touch(bb3, MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_FILE_MENU, "the menu of the file");
    await touch(bb3, [100, 100]);
    await touch(bb3, BACK);
    await waitForNoToast(bb3);
    await touch(bb3, MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_RECORDING_MENU, "the menu of the recording");
    await touch(bb3, [100, 100]);
    await touch(bb3, BACK);
    await waitForRecordings(bb3, "the list");

    // the analysis of the other one and Back
    await touch(bb3, recordingRow(1));
    await waitForHistory(bb3, "the first recording");
    await chooseInMenu(bb3, PAGE.HISTORY_RECORDING_MENU, ANALYSIS);
    await waitForPage(bb3, page => page === PAGE.ANALYSIS, "the analysis");
    await touch(bb3, BACK);
    await waitForHistory(bb3, "the first recording again");
    await touch(bb3, BACK);
    await waitForRecordings(bb3, "the list");

    // it is deleted, the list is shown again
    await touch(bb3, recordingRow(1));
    await chooseInMenu(bb3, PAGE.HISTORY_RECORDING_MENU, DELETE);
    await touch(bb3, YES);
    await waitForRecordings(bb3, "the list without it");
    assert.deepEqual((await getRecordings(bb3)).map(r => r.id), [second.id]);
    await touch(bb3, BACK);
    await waitForMainMenu(bb3, "Back from the list");
    assert.deepEqual(await bb3.errors(), []);
});

test("recordings on the display: in the history, an event, a part of the history", { slots, simOnly: true }, async bb3 => {
    const first = await record(bb3, 3, "first");
    await openRecordings(bb3);
    await touch(bb3, recordingRow(0));
    await waitForHistory(bb3, "the recording");
    await chooseInMenu(bb3, PAGE.HISTORY_RECORDING_MENU, SHOW_IN_HISTORY);
    await sleep(1000);

    // the time shown is the one of the recording and a bit more
    await chooseInMenu(bb3, PAGE.HISTORY_MENU, SAVE_AS_RECORDING);
    await enterA(bb3);
    assert.match(await waitForToast(bb3, "Saved as"), /^Saved as a\b/);
    let [saved, ...others] = await getRecordings(bb3);
    assert.deepEqual([saved.name, saved.state, others.length], ["a", "DONE", 1]);
    assert.ok(saved.from <= first.from + 0.02 && saved.to >= first.to - 0.02 && saved.to - saved.from < 20, JSON.stringify([first, saved]));
    await touch(bb3, TOAST_BUTTON);
    await touch(bb3, MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_RECORDING_MENU, "the menu of the saved recording");
    await touch(bb3, [100, 100]);
    await touch(bb3, BACK);
    await waitForHistory(bb3, "the history");
    await touch(bb3, MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_MENU, "the menu of the history");
    await touch(bb3, [100, 100]);

    // the last event, the end of the recording, opens it
    await touch(bb3, DRAWER);
    await touch(bb3, EVENTS_TAB);
    await touch(bb3, [600, 80]);
    await chooseInMenu(bb3, PAGE.HISTORY_RECORDING_MENU, RENAME);
    await enterA(bb3);
    await sleep(500);
    assert.equal((await getRecordings(bb3)).find(r => r.id === first.id).name, "firsta");
    // Back: the history, the recording it was shown from, the list
    await touch(bb3, BACK);
    await touch(bb3, MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_MENU, "the menu of the history again");
    await touch(bb3, [100, 100]);
    await touch(bb3, BACK);
    await touch(bb3, MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_RECORDING_MENU, "the menu of the recording");
    await touch(bb3, [100, 100]);
    await touch(bb3, BACK);
    await waitForRecordings(bb3, "the list");

    // Back doesn't show a recording that was deleted
    await touch(bb3, recordingRow(1));
    await waitForHistory(bb3, "the recording from the list");
    await chooseInMenu(bb3, PAGE.HISTORY_RECORDING_MENU, SHOW_IN_HISTORY);
    await sleep(1000);
    await touch(bb3, [600, 80]);
    await chooseInMenu(bb3, PAGE.HISTORY_RECORDING_MENU, DELETE);
    await touch(bb3, YES);
    await sleep(500);
    await touch(bb3, MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_MENU, "the history after the recording was deleted");
    await touch(bb3, [100, 100]);
    await touch(bb3, BACK);
    await waitForRecordings(bb3, "the list, not the deleted recording");
    assert.deepEqual((await getRecordings(bb3)).map(r => r.id), [saved.id]);
    assert.deepEqual(await bb3.errors(), []);
});

test("recordings on the display: the history is off", {
    slots, simOnly: true,
    // a file is in the place of its folder
    beforeStart: stateDir => fs.writeFileSync(path.join(stateDir, "history"), "")
}, async bb3 => {
    await openRecordings(bb3);
    await touch(bb3, START_RECORDING);
    await touch(bb3, ITEM_U);
    await touch(bb3, START);
    assert.match(await waitForToast(bb3, "the history is off"), /history is off/i);
    assert.equal(await activePage(bb3), PAGE.DLOG_PARAMS);
    await bb3.write('SENS:DLOG:ITEM1 "U",(@101)');
    await bb3.expectError("INIT:DLOG", SCPI_ERROR_MASS_STORAGE_ERROR);
});
