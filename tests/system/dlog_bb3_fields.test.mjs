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

// The data logging of the fields of BB3+ itself (src/bb3/bb3_fields.h): the
// digital inputs DIN1 - DIN3 are the items "DIN1",(@0) .. "DIN3",(@0). The
// simulator samples the test counter (BB3PLUS_TEST_DIN_HZ): it counts up 50
// times a second, bit 0 is DIN1, so DIN1 changes every 20 ms, DIN2 every 40 ms
// and DIN3 every 80 ms, and the three bits always count up by one.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { REPO_ROOT, test } from "../lib/bb3test.mjs";
import { DATA_TYPE_BIT, readRecording } from "../lib/dlog.mjs";

const TEST_DIN_HZ = 50;
const env = { BB3PLUS_TEST_DIN_HZ: String(TEST_DIN_HZ) };

const BB3_ITEMS = '"DIN1",(@0),"DIN2",(@0),"DIN3",(@0)';

const master = JSON.parse(fs.readFileSync(path.join(REPO_ROOT, "src", "bb3-plus-shared.eez-project"), "utf8"));

// the value of the master color in each theme, as BB3+ writes it
function colorPerTheme(name) {
    const index = master.colors.findIndex(color => color.name === name);
    assert.notEqual(index, -1, name);
    return master.themes.map(theme => `${theme.name}=${theme.colors[index].toUpperCase()}`).join(";");
}

////////////////////////////////////////////////////////////////////////////////
// The commands

test("dlog BB3+ items: the catalog, set and query", { simOnly: true, env, slots: { 1: "dcp405plus" } }, async bb3 => {
    assert.equal(await bb3.query("SENS:DLOG:ITEM:CAT? (@0)"), BB3_ITEMS);
    // BB3+ itself first
    assert.equal(await bb3.query("SENS:DLOG:ITEM:CAT?"), `${BB3_ITEMS},"U",(@101),"I",(@101),"P",(@101)`);

    await bb3.write('SENS:DLOG:ITEM1 "din2",(@0)');
    await bb3.write('SENS:DLOG:ITEM2 "U",(@101)');
    assert.equal(await bb3.query("SENS:DLOG:ITEM1?"), '"DIN2",(@0)');
    assert.equal(await bb3.query("SENS:DLOG:ITEM2?"), '"U",(@101)');
    // once in the list
    await bb3.expectError('SENS:DLOG:ITEM3 "DIN2",(@0)', -224);

    // three inputs, bits only
    await bb3.expectError('SENS:DLOG:ITEM3 "DIN4",(@0)', -224);
    await bb3.expectError('SENS:DLOG:ITEM3 "DIN",(@0)', -224);
    // a module item is not on (@0), nor DIN1 of BB3+ on a module channel
    await bb3.expectError('SENS:DLOG:ITEM3 "U",(@0)', -224);
    await bb3.expectError('SENS:DLOG:ITEM3 "DIN1",(@101)', -224);
    // (@0) alone
    await bb3.expectError('SENS:DLOG:ITEM3 "DIN1",(@0,101)', -224);
    await bb3.expectError("SENS:DLOG:ITEM:CAT? (@0,101)", -224);
});

////////////////////////////////////////////////////////////////////////////////
// A recording

function findFile(dir, name) {
    for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
        const p = path.join(dir, entry.name);
        if (entry.isDirectory()) {
            const found = findFile(p, name);
            if (found) {
                return found;
            }
        } else if (entry.name == name) {
            return p;
        }
    }
    return null;
}

// the debug log records of the category (src/bb3/debug_log.h)
function debugLog(bb3, category) {
    const dir = path.join(bb3.sim.stateDir, "storage", "Debug");
    const records = [];
    for (const file of fs.readdirSync(dir).filter(name => name.endsWith(".jsonl")).sort()) {
        for (const line of fs.readFileSync(path.join(dir, file), "utf8").split("\n")) {
            if (line) {
                const record = JSON.parse(line);
                if (record.cat === category) {
                    records.push(record);
                }
            }
        }
    }
    return records;
}

// event_queue.h
const EVENT_WARNING_DLOG_SAMPLES_LOST = 26;

// The data logging lost no samples (a lost first sample would be a 0 in the file).
function checkLosses(bb3) {
    const lost = debugLog(bb3, "event").filter(record => record.id === EVENT_WARNING_DLOG_SAMPLES_LOST);
    assert.deepEqual(lost, [], "no DLOG samples lost");
}

// Records until the file is complete (or it is aborted after a while).
async function record(bb3, name, period, duration) {
    await bb3.write(`SENS:DLOG:PER ${period}`);
    await bb3.write(`SENS:DLOG:TIME ${duration}`);
    await bb3.write(`INIT:DLOG "/Recordings/${name}"`);
    const start = Date.now();
    for (;;) {
        await sleep(500);
        const file = findFile(bb3.sim.stateDir, name);
        if (file) {
            const recording = readRecording(file);
            if (recording.duration > 0) {
                return recording;
            }
        }
        if (Date.now() - start > (duration + 10) * 1000) {
            await bb3.write("ABOR:DLOG");
            await sleep(1000);
            const found = findFile(bb3.sim.stateDir, name);
            assert.ok(found, `${name} not found`);
            return readRecording(found);
        }
    }
}

// The runs of equal values of the bits (DIN1 + 2 DIN2 + 4 DIN3) of the rows:
// the inputs count up by one at the end of each run, the lengths of the runs
// but the first and the last.
function counterRuns(rows, columnIndexes) {
    const counts = rows.map(row => columnIndexes.reduce((value, column, bit) => value | (row.values[column] << bit), 0));
    const lengths = [];
    let runStart = 0;
    for (let i = 1; i < counts.length; i++) {
        if (counts[i] != counts[i - 1]) {
            assert.equal(counts[i], (counts[i - 1] + 1) % 8, `row ${i}: ${counts[i - 1]} -> ${counts[i]}`);
            lengths.push(i - runStart);
            runStart = i;
        }
    }
    return lengths.slice(1);
}

function checkBb3Column(column, pin) {
    const what = `DIN${pin}`;
    assert.equal(column.label, what);
    assert.equal(column.dataType, DATA_TYPE_BIT, what);
    assert.equal(column.module, "BB3+", what);
    // no slot, as the Studio export
    assert.equal(column.slot, undefined, what);
    assert.equal(column.channel, 1, what);
    assert.equal(column.slotLabel, "BB3+", what);
    assert.equal(column.channelLabel, "DIN", what);
    assert.equal(column.pinLabel, what);
    assert.equal(column.color, colorPerTheme("channel24"), what);
    assert.equal(column.channelColor, colorPerTheme("channel24"), what);
}

test("dlog BB3+ items: a recording of the inputs", { simOnly: true, env }, async bb3 => {
    await bb3.write('SENS:DLOG:ITEM1 "DIN1",(@0)');
    await bb3.write('SENS:DLOG:ITEM2 "DIN2",(@0)');
    await bb3.write('SENS:DLOG:ITEM3 "DIN3",(@0)');

    const { columns, rows } = await record(bb3, "bb3_din.dlog", 0.001, 2);
    assert.equal(columns.length, 3);
    columns.forEach((column, i) => checkBb3Column(column, i + 1));

    assert.equal(rows.length, 2000);
    assert.ok(rows.every(row => row.valid), "all the rows valid");
    checkLosses(bb3);
    // a step of the counter every 20 ms
    const runs = counterRuns(rows, [0, 1, 2]);
    assert.ok(runs.length >= 95, `runs ${runs.length}`);
    for (const length of runs) {
        assert.ok(length >= 19 && length <= 21, `run of ${length} rows`);
    }
});

// A board on which DIN2 can't be sampled: the second bit is DIN3.
test("dlog BB3+ items: without DIN2", { simOnly: true, env: { ...env, BB3PLUS_TEST_DIN_PINS: "1,3" } }, async bb3 => {
    assert.equal(await bb3.query("SENS:DLOG:ITEM:CAT?"), '"DIN1",(@0),"DIN3",(@0)');
    await bb3.expectError('SENS:DLOG:ITEM1 "DIN2",(@0)', -224);
    await bb3.write('SENS:DLOG:ITEM1 "DIN1",(@0)');
    await bb3.write('SENS:DLOG:ITEM2 "DIN3",(@0)');
    assert.equal(await bb3.query("SENS:DLOG:ITEM2?"), '"DIN3",(@0)');

    const { columns, rows } = await record(bb3, "bb3_din13.dlog", 0.001, 2);
    assert.equal(columns.length, 2);
    checkBb3Column(columns[0], 1);
    checkBb3Column(columns[1], 3);
    checkLosses(bb3);
    // the bits 0 and 2 of the counter: a step every 20 ms and every 80 ms
    [20, 80].forEach((length, column) => {
        const steps = [];
        rows.forEach((row, i) => i > 0 && row.values[column] != rows[i - 1].values[column] && steps.push(i));
        assert.ok(steps.length > 20, `${steps.length} steps`);
        steps.slice(1).forEach((step, i) => assert.ok(Math.abs(step - steps[i] - length) <= 1, `${step - steps[i]} rows`));
    });

    // the file made of the recording in the history: all the bits of the field too
    const id = (await bb3.query("SENS:HIST:REC:CAT?")).split(",")[1];
    await bb3.write(`SENS:HIST:REC:EXP ${id},"/Recordings/bb3_din13_export.dlog"`);
    for (const end = Date.now() + 10000; !(await bb3.query("SENS:HIST:EXP?")).startsWith('"DONE"'); await sleep(100)) {
        assert.ok(Date.now() < end, "the export is not finished");
    }
    const exported = readRecording(findFile(bb3.sim.stateDir, "bb3_din13_export.dlog"));
    checkBb3Column(exported.columns[0], 1);
    checkBb3Column(exported.columns[1], 3);
});

test("dlog BB3+ items: a recording with a module channel", { simOnly: true, env, slots: { 1: "dcp405plus" }, timeout: 180000 }, async bb3 => {
    // the module column first: the rows are its readings, the inputs are
    // mapped to them by the sync pulses (one every second)
    await bb3.write('SENS:DLOG:ITEM1 "U",(@101)');
    await bb3.write('SENS:DLOG:ITEM2 "DIN1",(@0)');
    await bb3.write('SENS:DLOG:ITEM3 "DIN2",(@0)');
    await bb3.write('SENS:DLOG:ITEM4 "DIN3",(@0)');

    const { columns, rows } = await record(bb3, "bb3_din_u.dlog", 0.001, 4);
    assert.equal(columns.length, 4);
    assert.equal(columns[0].label, "U");
    assert.equal(columns[0].slot, 1);
    columns.slice(1).forEach((column, i) => checkBb3Column(column, i + 1));

    assert.equal(rows.length, 4000);
    assert.ok(rows.every(row => row.valid), "all the rows valid");
    assert.ok(rows.every(row => Number.isFinite(row.values[0])), "U in every row");
    checkLosses(bb3);
    const runs = counterRuns(rows, [1, 2, 3]);
    assert.ok(runs.length >= 190, `runs ${runs.length}`);
    for (const length of runs) {
        assert.ok(length >= 19 && length <= 21, `run of ${length} rows`);
    }
});

test("dlog BB3+ items: a slow recording with a module channel", { simOnly: true, env, slots: { 1: "dcp405plus" }, timeout: 180000 }, async bb3 => {
    // rows of 100 ms: the module readings averaged, an input is 1 if it was 1
    // at any time of the row (DIN1 changes every 20 ms)
    await bb3.write('SENS:DLOG:ITEM1 "U",(@101)');
    await bb3.write('SENS:DLOG:ITEM2 "DIN1",(@0)');

    const { rows } = await record(bb3, "bb3_din_slow.dlog", 0.1, 3);
    assert.equal(rows.length, 30);
    assert.ok(rows.every(row => row.valid && row.values[1] === 1), "all the rows valid, DIN1 is 1");
    checkLosses(bb3);
});
