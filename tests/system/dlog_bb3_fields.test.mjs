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
    assert.equal(await bb3.query("SENS:DLOG:ITEM:CAT?"), `${BB3_ITEMS},"U",(@101),"I",(@101)`);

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

const FIELD_ID_DATA_CONTAINS_SAMPLE_VALIDITY_BIT = 4;
const FIELD_ID_DATA_SIZE = 5;
const FIELD_ID_Y_DATA_TYPE = 31;
const FIELD_ID_Y_LABEL = 34;
const FIELD_ID_Y_MODULE = 39;
const FIELD_ID_Y_SLOT = 40;
const FIELD_ID_Y_CHANNEL = 41;
const FIELD_ID_Y_SLOT_LABEL = 42;
const FIELD_ID_Y_CHANNEL_LABEL = 43;
const FIELD_ID_Y_PIN_LABEL = 44;
const FIELD_ID_Y_COLOR = 45;
const FIELD_ID_Y_CHANNEL_COLOR = 46;

const DATA_TYPE_BIT = 0;
const DATA_TYPE_FLOAT = 19;

const STRING_FIELDS = {
    [FIELD_ID_Y_LABEL]: "label",
    [FIELD_ID_Y_MODULE]: "module",
    [FIELD_ID_Y_SLOT_LABEL]: "slotLabel",
    [FIELD_ID_Y_CHANNEL_LABEL]: "channelLabel",
    [FIELD_ID_Y_PIN_LABEL]: "pinLabel",
    [FIELD_ID_Y_COLOR]: "color",
    [FIELD_ID_Y_CHANNEL_COLOR]: "channelColor"
};

// The columns (1 ..) with their meta fields and the rows: a row is the
// values of the columns (a bit 0 or 1), valid false if its validity bit is 0.
function readRecording(file) {
    const b = fs.readFileSync(file);
    assert.equal(b.readUInt32LE(0), 0x2d5a4545);
    assert.equal(b.readUInt32LE(4), 0x474f4c44);
    const numColumns = b.readUInt16LE(10);
    const dataOffset = b.readUInt32LE(12);

    // index 0 is the default Y axis
    const columns = [];
    for (let i = 0; i <= numColumns; i++) {
        columns.push({});
    }
    let validityBit = false;
    let dataSize = 0;
    let offset = 16;
    while (offset < dataOffset) {
        const size = b.readUInt16LE(offset);
        if (size < 3) {
            break;
        }
        const id = b.readUInt8(offset + 2);
        if (id == FIELD_ID_DATA_SIZE) {
            dataSize = b.readUInt32LE(offset + 3);
        } else if (id == FIELD_ID_DATA_CONTAINS_SAMPLE_VALIDITY_BIT) {
            validityBit = b.readUInt8(offset + 3) != 0;
        } else if (id >= 30 && id <= FIELD_ID_Y_CHANNEL_COLOR && id != 36) {
            const column = columns[b.readUInt8(offset + 3)];
            const value = offset + 4;
            if (STRING_FIELDS[id]) {
                column[STRING_FIELDS[id]] = b.toString("utf8", value, offset + size);
            } else if (id == FIELD_ID_Y_DATA_TYPE) {
                column.dataType = b.readUInt8(value);
            } else if (id == FIELD_ID_Y_SLOT) {
                column.slot = b.readUInt8(value);
            } else if (id == FIELD_ID_Y_CHANNEL) {
                column.channel = b.readUInt8(value);
            }
        }
        offset += size;
    }
    // a column starts as a copy of the default Y axis
    columns[0].dataType ??= DATA_TYPE_FLOAT;
    for (let i = 1; i <= numColumns; i++) {
        columns[i] = { ...columns[0], ...columns[i] };
    }

    // the row layout: the validity bit, the bit columns from the most
    // significant bit of a byte down, the other columns from the next byte
    const layout = [];
    let bit = validityBit ? 1 : 0;
    for (let i = 1; i <= numColumns; i++) {
        if (columns[i].dataType == DATA_TYPE_BIT) {
            layout.push({ byte: Math.floor(bit / 8), bit: 7 - (bit % 8), float: false });
            bit++;
        } else {
            assert.equal(columns[i].dataType, DATA_TYPE_FLOAT, `column ${i}`);
            const byte = Math.ceil(bit / 8);
            layout.push({ byte, float: true });
            bit = (byte + 4) * 8;
        }
    }
    const rowSize = Math.ceil(bit / 8);

    const rows = [];
    for (let r = 0; r < dataSize; r++) {
        const row = dataOffset + r * rowSize;
        if (row + rowSize > b.length) {
            break;
        }
        const values = layout.map(l => (l.float ? b.readFloatLE(row + l.byte) : (b[row + l.byte] >> l.bit) & 1));
        rows.push({ valid: !validityBit || (b[row] & 0x80) != 0, values });
    }
    return { columns: columns.slice(1), rows };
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

// The din stream started at a sync pulse and the data logging lost no
// samples (a lost first sample would be a 0 in the file).
function checkStartAndLosses(bb3) {
    const started = debugLog(bb3, "din").filter(record => /started at the sync pulse/.test(record.msg));
    assert.equal(started.length, 1, "din stream started at a sync pulse once");
    const lost = debugLog(bb3, "event").filter(record => record.id === EVENT_WARNING_DLOG_SAMPLES_LOST);
    assert.deepEqual(lost, [], "no DLOG samples lost");
}

// Records until the file has all the rows of the duration (or it is
// aborted after a while).
async function record(bb3, name, period, duration) {
    // the din category is level 3
    await bb3.write("DEBU:LOG:LEV 3");
    await bb3.write(`SENS:DLOG:PER ${period}`);
    await bb3.write(`SENS:DLOG:TIME ${duration}`);
    await bb3.write(`INIT:DLOG "/Recordings/${name}"`);
    const numRows = Math.round(duration / period) + 1;
    const start = Date.now();
    for (;;) {
        await sleep(500);
        const file = findFile(bb3.sim.stateDir, name);
        if (file) {
            const recording = readRecording(file);
            if (recording.rows.length >= numRows) {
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

    assert.equal(rows.length, 2001);
    assert.ok(rows.every(row => row.valid), "all the rows valid");
    checkStartAndLosses(bb3);
    // a step of the counter every 20 ms
    const runs = counterRuns(rows, [0, 1, 2]);
    assert.ok(runs.length >= 95, `runs ${runs.length}`);
    for (const length of runs) {
        assert.ok(length >= 19 && length <= 21, `run of ${length} rows`);
    }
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

    assert.equal(rows.length, 4001);
    assert.ok(rows.every(row => row.valid), "all the rows valid");
    assert.ok(rows.every(row => Number.isFinite(row.values[0])), "U in every row");
    checkStartAndLosses(bb3);
    const runs = counterRuns(rows, [1, 2, 3]);
    assert.ok(runs.length >= 190, `runs ${runs.length}`);
    for (const length of runs) {
        assert.ok(length >= 19 && length <= 21, `run of ${length} rows`);
    }
});

test("dlog BB3+ items: a slow recording with a module channel", { simOnly: true, env, slots: { 1: "dcp405plus" }, timeout: 180000 }, async bb3 => {
    // rows of 100 ms: the module readings averaged, the inputs read at the
    // row period
    await bb3.write('SENS:DLOG:ITEM1 "U",(@101)');
    await bb3.write('SENS:DLOG:ITEM2 "DIN1",(@0)');

    const { rows } = await record(bb3, "bb3_din_slow.dlog", 0.1, 3);
    assert.equal(rows.length, 31);
    assert.ok(rows.every(row => row.valid), "all the rows valid");
    checkStartAndLosses(bb3);
});
