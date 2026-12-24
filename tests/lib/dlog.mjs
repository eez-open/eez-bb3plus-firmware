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

// Reads and makes a DLOG file (src/bb3/dlog/dlog_file.h).

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

const FIELD_ID_COMMENT = 1;
const FIELD_ID_START_TIME = 2;
const FIELD_ID_DURATION = 3;
const FIELD_ID_DATA_CONTAINS_SAMPLE_VALIDITY_BIT = 4;
const FIELD_ID_DATA_SIZE = 5;
const FIELD_ID_BOOKMARKS_SIZE = 6;
const FIELD_ID_X_UNIT = 10;
const FIELD_ID_X_STEP = 11;
const FIELD_ID_X_RANGE_MIN = 12;
const FIELD_ID_Y_UNIT = 30;
const FIELD_ID_Y_DATA_TYPE = 31;
const FIELD_ID_Y_RANGE_MIN = 32;
const FIELD_ID_Y_RANGE_MAX = 33;
const FIELD_ID_Y_LABEL = 34;
const FIELD_ID_Y_MODULE = 39;
const FIELD_ID_Y_SLOT = 40;
const FIELD_ID_Y_CHANNEL = 41;
const FIELD_ID_Y_SLOT_LABEL = 42;
const FIELD_ID_Y_CHANNEL_LABEL = 43;
const FIELD_ID_Y_PIN_LABEL = 44;
const FIELD_ID_Y_COLOR = 45;
const FIELD_ID_Y_CHANNEL_COLOR = 46;

export const DATA_TYPE_BIT = 0;
export const DATA_TYPE_FLOAT = 19;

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
// The start time (UTC, seconds since 1970), the duration, the period, the unit of the X axis, the comment
// and the bookmarks (the row and the text).
export function readRecording(file) {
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
    let numBookmarks = 0;
    let startTime;
    let duration;
    let period;
    let xUnit;
    let xMin;
    let comment;
    let offset = 16;
    while (offset < dataOffset) {
        const size = b.readUInt16LE(offset);
        if (size < 3) {
            break;
        }
        const id = b.readUInt8(offset + 2);
        if (id == FIELD_ID_DATA_SIZE) {
            dataSize = b.readUInt32LE(offset + 3);
        } else if (id == FIELD_ID_BOOKMARKS_SIZE) {
            numBookmarks = b.readUInt32LE(offset + 3);
        } else if (id == FIELD_ID_START_TIME) {
            startTime = b.readUInt32LE(offset + 3);
        } else if (id == FIELD_ID_DURATION) {
            duration = b.readDoubleLE(offset + 3);
        } else if (id == FIELD_ID_X_UNIT) {
            xUnit = b.readUInt8(offset + 3);
        } else if (id == FIELD_ID_X_STEP) {
            period = b.readFloatLE(offset + 3);
        } else if (id == FIELD_ID_X_RANGE_MIN) {
            xMin = b.readFloatLE(offset + 3);
        } else if (id == FIELD_ID_COMMENT) {
            comment = b.toString("utf8", offset + 3, offset + size);
        } else if (id == FIELD_ID_DATA_CONTAINS_SAMPLE_VALIDITY_BIT) {
            validityBit = b.readUInt8(offset + 3) != 0;
        } else if (id >= 30 && id <= FIELD_ID_Y_CHANNEL_COLOR && id != 36) {
            const column = columns[b.readUInt8(offset + 3)];
            const value = offset + 4;
            if (STRING_FIELDS[id]) {
                column[STRING_FIELDS[id]] = b.toString("utf8", value, offset + size);
            } else if (id == FIELD_ID_Y_DATA_TYPE) {
                column.dataType = b.readUInt8(value);
            } else if (id == FIELD_ID_Y_UNIT) {
                column.unit = b.readUInt8(value);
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

    const bookmarks = [];
    const index = dataOffset + dataSize * rowSize;
    const texts = index + (numBookmarks + 1) * 8;
    for (let i = 0; i < numBookmarks; i++) {
        const entry = index + i * 8;
        bookmarks.push({
            row: b.readUInt32LE(entry),
            text: b.toString("utf8", texts + b.readUInt32LE(entry + 4), texts + b.readUInt32LE(entry + 12))
        });
    }
    return { columns: columns.slice(1), rows, startTime, duration, period, xUnit, xMin, comment, bookmarks };
}

// U is 10 V and a sine of 5 V. I has only odd harmonics: 1 A, 0.5 A of the third one and
// 0.25 A of the fifth one.
export const WAVEFORM = {
    frequency: 50, period: 0.001, numRows: 4000,
    getValues: angle => [10 + 5 * Math.sin(angle), Math.sin(angle) + 0.5 * Math.sin(3 * angle) + 0.25 * Math.sin(5 * angle)]
};

// 230 V and a current of 1 A in phase with it, 230 W, with odd harmonics (RMS in A).
const MAINS_HARMONICS = { 1: 1, 3: 0.5, 5: 0.3, 7: 0.2, 9: 0.09, 11: 0.1 };
export const MAINS_WAVEFORM = {
    frequency: 50, period: 0.0001, numRows: 40000, harmonics: MAINS_HARMONICS,
    getValues: angle => [
        230 * Math.SQRT2 * Math.sin(angle),
        Object.entries(MAINS_HARMONICS).reduce((sum, [number, rms]) => sum + rms * Math.SQRT2 * Math.sin(number * angle), 0)
    ]
};

// Makes a DLOG file with known signals, U and I of channel 1, from the header of a real
// recording. Returns its path in the storage of BB3+.
export async function makeWaveform(bb3, waveform = WAVEFORM) {
    const { frequency, period, numRows, getValues } = waveform;
    for (const command of ['SENS:DLOG:ITEM1 "U",(@101)', 'SENS:DLOG:ITEM2 "I",(@101)', `SENS:DLOG:PER ${period}`, 'INIT:DLOG "/Recordings/one.dlog"']) {
        await bb3.write(command);
    }
    await sleep(1000);
    await bb3.write("ABOR:DLOG");
    await sleep(500);
    const dir = path.join(bb3.sim.stateDir, "storage", "Recordings");
    const recording = fs.readFileSync(path.join(dir, "one.dlog"));
    const header = Buffer.from(recording.subarray(0, recording.readUInt32LE(12)));
    for (let offset = 16; offset < header.length && header.readUInt16LE(offset) >= 3; offset += header.readUInt16LE(offset)) {
        if (header.readUInt8(offset + 2) === FIELD_ID_DATA_SIZE) {
            header.writeUInt32LE(numRows, offset + 3);
        } else if (header.readUInt8(offset + 2) === FIELD_ID_X_STEP) {
            // the module can have another one
            header.writeFloatLE(period, offset + 3);
        }
    }
    const rows = Buffer.alloc(numRows * 8);
    for (let i = 0; i < numRows; i++) {
        const [u, current] = getValues(2 * Math.PI * frequency * i * period);
        rows.writeFloatLE(u, i * 8);
        rows.writeFloatLE(current, i * 8 + 4);
    }
    fs.writeFileSync(path.join(dir, "wave.dlog"), Buffer.concat([header, rows]));
    return "/Recordings/wave.dlog";
}
