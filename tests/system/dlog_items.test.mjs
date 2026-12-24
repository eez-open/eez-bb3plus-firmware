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

// The data logging items (SENSe:DLOG:ITEM...): every sampled field of a
// module can be logged, addressed by its label and channel, and a recording
// has the parts of the column names and the colors in its meta fields (see
// dlog_file.h).

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { REPO_ROOT, test } from "../lib/bb3test.mjs";
import { moduleProjectFields } from "../lib/module-project.mjs";

const slots = { 1: "dcp405plus", 2: "dcp405plus", 4: "mio168plus", 5: "demo-psu" };
const options = { slots, simOnly: true, timeout: 180000 };

// what can be logged, by channel: the streams in the order of the module fields, then the
// computed fields
const CATALOG = {
    "101": ["U", "I", "P"],
    "201": ["U", "I", "P"],
    "401": ["DIN1", "DIN2", "DIN3", "DIN4", "DIN5", "DIN6", "DIN7", "DIN8"],
    "403": ["AIN1"],
    "404": ["AIN2"],
    "405": ["AIN3"],
    "406": ["AIN4"],
    "501": ["U", "I", "P"],
    "502": ["DIN1", "DIN2", "DIN3", "DIN4"]
};

const catalogAnswer = channels => channels.flatMap(ch => CATALOG[ch].map(label => `"${label}",(@${ch})`)).join(",");

////////////////////////////////////////////////////////////////////////////////
// The commands

test("dlog items: set, query, delete, clear", options, async bb3 => {
    assert.equal(await bb3.queryInt("SENS:DLOG:ITEM:COUN?"), 0);
    await bb3.expectError("SENS:DLOG:ITEM1?", -114);
    // n from 1 to the count + 1
    await bb3.expectError('SENS:DLOG:ITEM2 "U",(@101)', -114);

    // the label without case
    await bb3.write('SENS:DLOG:ITEM1 "u",(@101)');
    await bb3.write('SENS:DLOG:ITEM2 "I",(@101)');
    await bb3.write('SENS:DLOG:ITEM3 "DIN3",(@401)');
    await bb3.write('SENS:DLOG:ITEM4 "AIN2",(@404)');
    assert.equal(await bb3.queryInt("SENS:DLOG:ITEM:COUN?"), 4);
    assert.equal(await bb3.query("SENS:DLOG:ITEM1?"), '"U",(@101)');
    assert.equal(await bb3.query("SENS:DLOG:ITEM3?"), '"DIN3",(@401)');
    assert.equal(await bb3.query("SENS:DLOG:ITEM4?"), '"AIN2",(@404)');

    // replace: the same item again, another item
    await bb3.write('SENS:DLOG:ITEM1 "U",(@101)');
    await bb3.write('SENS:DLOG:ITEM1 "U",(@201)');
    assert.equal(await bb3.query("SENS:DLOG:ITEM1?"), '"U",(@201)');

    // the later items move up
    await bb3.write("SENS:DLOG:ITEM2:DEL");
    assert.equal(await bb3.queryInt("SENS:DLOG:ITEM:COUN?"), 3);
    assert.equal(await bb3.query("SENS:DLOG:ITEM2?"), '"DIN3",(@401)');
    assert.equal(await bb3.query("SENS:DLOG:ITEM3?"), '"AIN2",(@404)');
    await bb3.expectError("SENS:DLOG:ITEM4:DEL", -114);

    await bb3.write("SENS:DLOG:ITEM:CLE");
    assert.equal(await bb3.queryInt("SENS:DLOG:ITEM:COUN?"), 0);
});

test("dlog items: errors", options, async bb3 => {
    // a label the channel doesn't have
    await bb3.expectError('SENS:DLOG:ITEM1 "R",(@101)', -224);
    await bb3.expectError('SENS:DLOG:ITEM1 "AIN1",(@404)', -224);
    // DIN has 4 bits in the demo module
    await bb3.expectError('SENS:DLOG:ITEM1 "DIN5",(@502)', -224);
    // a bit field only by bits
    await bb3.expectError('SENS:DLOG:ITEM1 "DIN",(@401)', -224);
    // longer than any label
    await bb3.expectError('SENS:DLOG:ITEM1 "ABCDEFGHIJKLMNOP",(@101)', -224);
    // the channel is required, one channel
    await bb3.expectError('SENS:DLOG:ITEM1 "U"', -109);
    await bb3.expectError('SENS:DLOG:ITEM1 "U",(@101,201)', -241);
    // no module in slot 3: the channel doesn't exist
    await bb3.expectError('SENS:DLOG:ITEM1 "U",(@301)', -224);

    // an item is in the list once
    await bb3.write('SENS:DLOG:ITEM1 "U",(@101)');
    await bb3.write('SENS:DLOG:ITEM2 "I",(@101)');
    await bb3.expectError('SENS:DLOG:ITEM3 "U",(@101)', -224);
    await bb3.expectError('SENS:DLOG:ITEM2 "U",(@101)', -224);

    // not while the data logging is initiated
    await bb3.write("TRIG:DLOG:SOUR BUS");
    await bb3.write('INIT:DLOG "/Recordings/items.dlog"');
    try {
        await bb3.expectError('SENS:DLOG:ITEM3 "DIN1",(@401)', 752);
        await bb3.expectError("SENS:DLOG:ITEM1:DEL", 752);
        await bb3.expectError("SENS:DLOG:ITEM:CLE", 752);
        // the queries work
        assert.equal(await bb3.queryInt("SENS:DLOG:ITEM:COUN?"), 2);
        assert.equal(await bb3.query("SENS:DLOG:ITEM2?"), '"I",(@101)');
    } finally {
        await bb3.write("ABOR:DLOG");
    }

    // *RST: no items
    await bb3.write("*RST");
    assert.equal(await bb3.queryInt("SENS:DLOG:ITEM:COUN?"), 0);
});

test("dlog items: the catalog", options, async bb3 => {
    assert.equal(await bb3.query("SENS:DLOG:ITEM:CAT? (@101)"), catalogAnswer(["101"]));
    assert.equal(await bb3.query("SENS:DLOG:ITEM:CAT? (@401,502)"), catalogAnswer(["401", "502"]));
    // the DOUT channel (402) has nothing to log
    assert.equal(await bb3.query("SENS:DLOG:ITEM:CAT? (@402)"), '""');
    // all the channels, the inputs of BB3+ itself first (dlog_bb3_fields.test.mjs)
    assert.equal(await bb3.query("SENS:DLOG:ITEM:CAT?"), `"DIN1",(@0),"DIN2",(@0),"DIN3",(@0),${catalogAnswer(Object.keys(CATALOG))}`);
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

const FIELD_ID_DATA_SIZE = 5;
const FIELD_ID_Y_UNIT = 30;
const FIELD_ID_Y_DATA_TYPE = 31;
const FIELD_ID_Y_RANGE_MIN = 32;
const FIELD_ID_Y_RANGE_MAX = 33;
const FIELD_ID_Y_LABEL = 34;
const FIELD_ID_Y_CHANNEL_INDEX = 35;
const FIELD_ID_Y_MODULE = 39;
const FIELD_ID_Y_SLOT = 40;
const FIELD_ID_Y_CHANNEL = 41;
const FIELD_ID_Y_SLOT_LABEL = 42;
const FIELD_ID_Y_CHANNEL_LABEL = 43;
const FIELD_ID_Y_PIN_LABEL = 44;
const FIELD_ID_Y_COLOR = 45;
const FIELD_ID_Y_CHANNEL_COLOR = 46;

const STRING_FIELDS = {
    [FIELD_ID_Y_LABEL]: "label",
    [FIELD_ID_Y_MODULE]: "module",
    [FIELD_ID_Y_SLOT_LABEL]: "slotLabel",
    [FIELD_ID_Y_CHANNEL_LABEL]: "channelLabel",
    [FIELD_ID_Y_PIN_LABEL]: "pinLabel",
    [FIELD_ID_Y_COLOR]: "color",
    [FIELD_ID_Y_CHANNEL_COLOR]: "channelColor"
};

// the Y axis fields of the columns (index 1 ..), the ids of all the
// meta fields and the number of rows
function readColumns(file) {
    const b = fs.readFileSync(file);
    assert.equal(b.readUInt32LE(0), 0x2d5a4545);
    assert.equal(b.readUInt32LE(4), 0x474f4c44);
    const numColumns = b.readUInt16LE(10);
    const dataOffset = b.readUInt32LE(12);
    const columns = {};
    const ids = new Set();
    let dataSize = 0;
    let offset = 16;
    while (offset < dataOffset) {
        const size = b.readUInt16LE(offset);
        if (size < 3) {
            break;
        }
        const id = b.readUInt8(offset + 2);
        ids.add(id);
        if (id == FIELD_ID_DATA_SIZE) {
            dataSize = b.readUInt32LE(offset + 3);
        } else if (id >= FIELD_ID_Y_UNIT && id <= FIELD_ID_Y_CHANNEL_COLOR && id != 36) {
            const index = b.readUInt8(offset + 3);
            const column = (columns[index] ??= {});
            const value = offset + 4;
            if (STRING_FIELDS[id]) {
                column[STRING_FIELDS[id]] = b.toString("utf8", value, offset + size);
            } else if (id == FIELD_ID_Y_UNIT) {
                column.unit = b.readUInt8(value);
            } else if (id == FIELD_ID_Y_DATA_TYPE) {
                column.dataType = b.readUInt8(value);
            } else if (id == FIELD_ID_Y_RANGE_MIN) {
                column.rangeMin = b.readFloatLE(value);
            } else if (id == FIELD_ID_Y_RANGE_MAX) {
                column.rangeMax = b.readFloatLE(value);
            } else if (id == FIELD_ID_Y_SLOT) {
                column.slot = b.readUInt8(value);
            } else if (id == FIELD_ID_Y_CHANNEL) {
                column.channel = b.readUInt8(value);
            }
        }
        offset += size;
    }
    return { numColumns, columns, ids, dataSize };
}

const readProject = (...parts) => JSON.parse(fs.readFileSync(path.join(...parts), "utf8"));
const master = readProject(REPO_ROOT, "src", "bb3-plus-shared.eez-project");
const MODULE_PROJECTS = {
    dcp405plus: readProject(REPO_ROOT, "modules", "module-dcp405plus", "src", "module-dcp405plus.eez-project"),
    mio168plus: readProject(REPO_ROOT, "modules", "module-mio168plus", "src", "module-mio168plus.eez-project"),
    "demo-psu": readProject(REPO_ROOT, "modules", "module-demo-psu", "src", "module-demo-psu.eez-project")
};

// the field color of the item of the module in the slot, per theme, as BB3+
// writes it
function fieldColor(slot, label) {
    const project = MODULE_PROJECTS[slots[slot]];
    const field = moduleProjectFields(project).find(v => (v.bb3ModuleFieldSampled || v.bb3ModuleFieldProduct) && (v.bb3ModuleFieldLabel == label || (v.bb3ModuleFieldBits && label.startsWith(v.bb3ModuleFieldLabel))));
    assert.ok(field, `slot ${slot}: ${label}`);
    const color = project.colors.find(c => c.name == field.bb3ModuleFieldColor);
    assert.ok(color, field.bb3ModuleFieldColor);
    return master.themes.map(theme => `${theme.name}=${color.themeValues[theme.name].toUpperCase()}`).join(";");
}

test("dlog items: a recording from four modules, with the parts of the names and the colors", options, async bb3 => {
    const items = Object.entries(CATALOG).flatMap(([ch, labels]) => labels.map(label => [label, ch]));
    // the order of the items, not the order of the channels
    items.reverse();
    for (let i = 0; i < items.length; i++) {
        await bb3.write(`SENS:DLOG:ITEM${i + 1} "${items[i][0]}",(@${items[i][1]})`);
    }
    assert.equal(await bb3.queryInt("SENS:DLOG:ITEM:COUN?"), items.length);

    await bb3.write('SYST:CHAN:LAB (@201),"Heat"');
    await bb3.write("SENS:DLOG:PER 0.01");
    await bb3.write("SENS:DLOG:TIME 2");
    await bb3.write('INIT:DLOG "/Recordings/items.dlog"');
    await sleep(4000);
    await bb3.write("ABOR:DLOG");
    await sleep(1000);

    const file = findFile(bb3.sim.stateDir, "items.dlog");
    assert.ok(file, "items.dlog not found");
    const { numColumns, columns, ids, dataSize } = readColumns(file);
    assert.equal(numColumns, items.length);
    // the rows of 2 s at 10 ms
    assert.ok(dataSize >= 150 && dataSize <= 210, `rows ${dataSize}`);
    assert.equal(ids.has(FIELD_ID_Y_CHANNEL_INDEX), false);

    const MODULE_NAMES = { 1: "DCP405+", 2: "DCP405+", 4: "MIO168+", 5: "Demo PSU" };
    for (let i = 0; i < items.length; i++) {
        const [label, ch] = items[i];
        const slot = Number(ch[0]);
        const channel = Number(ch.slice(1));
        const column = columns[i + 1];
        const what = `column ${i + 1} ${label} (@${ch})`;
        assert.equal(column.label, label, what);
        assert.equal(column.module, MODULE_NAMES[slot], what);
        assert.equal(column.slot, slot, what);
        assert.equal(column.channel, channel, what);
        assert.ok(column.slotLabel, what);
        assert.ok(column.channelLabel, what);
        assert.equal(column.color, fieldColor(slot, label), what);
        assert.match(column.channelColor, /^Dark=#[0-9A-F]{6,8};Light=#[0-9A-F]{6,8};Legacy=#[0-9A-F]{6,8}$/, what);
        if (label.startsWith("DIN")) {
            // DATA_TYPE_BIT, 0 - 1
            assert.equal(column.dataType, 0, what);
            assert.ok(column.pinLabel, what);
            assert.equal(column.rangeMin, 0, what);
            assert.equal(column.rangeMax, 1, what);
        } else {
            // the full range of the samples
            assert.equal(column.pinLabel, undefined, what);
            assert.ok(column.rangeMin < column.rangeMax, what);
        }
        if (label == "U") {
            // UNIT_VOLT
            assert.equal(column.unit, 1, what);
        } else if (label == "I") {
            // UNIT_AMPER
            assert.equal(column.unit, 3, what);
        } else if (label == "P") {
            // UNIT_WATT
            assert.equal(column.unit, 6, what);
        }
    }

    const heat = items.findIndex(([label, ch]) => label == "U" && ch == "201");
    assert.equal(columns[heat + 1].channelLabel, "Heat");
});
