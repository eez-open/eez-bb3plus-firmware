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
import zlib from "node:zlib";

const FIELD_ID_COMMENT = 1;
const FIELD_ID_START_TIME = 2;
const FIELD_ID_DURATION = 3;
const FIELD_ID_DATA_CONTAINS_SAMPLE_VALIDITY_BIT = 4;
const FIELD_ID_DATA_SIZE = 5;
const FIELD_ID_BOOKMARKS_SIZE = 6;
const FIELD_ID_X_UNIT = 10;
const FIELD_ID_X_STEP = 11;
const FIELD_ID_X_RANGE_MIN = 12;
const FIELD_ID_X_ROW_TYPE = 16;
const FIELD_ID_Y_UNIT = 30;
const FIELD_ID_Y_DATA_TYPE = 31;
const FIELD_ID_Y_RANGE_MIN = 32;
const FIELD_ID_Y_RANGE_MAX = 33;
const FIELD_ID_Y_LABEL = 34;
const FIELD_ID_Y_SCALE_TYPE = 36;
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

export const SCALE_TYPE_LINEAR = 0;
export const SCALE_TYPE_LOGARITHMIC = 1;

export const ROW_TYPE_UNKNOWN = 0;
export const ROW_TYPE_POINT = 1;
export const ROW_TYPE_INTERVAL = 2;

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
// The start time (UTC, seconds since 1970), the duration, the period, the unit of the X axis, what a row is,
// the scale of the Y axis, the comment and the bookmarks (the row and the text).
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
    let rowType;
    let yScaleType;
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
        } else if (id == FIELD_ID_X_ROW_TYPE) {
            rowType = b.readUInt8(offset + 3);
        } else if (id == FIELD_ID_Y_SCALE_TYPE) {
            yScaleType = b.readUInt8(offset + 3);
        } else if (id == FIELD_ID_COMMENT) {
            comment = b.toString("utf8", offset + 3, offset + size);
        } else if (id == FIELD_ID_DATA_CONTAINS_SAMPLE_VALIDITY_BIT) {
            validityBit = b.readUInt8(offset + 3) != 0;
        } else if (id >= 30 && id <= FIELD_ID_Y_CHANNEL_COLOR) {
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
    return { columns: columns.slice(1), rows, startTime, duration, period, xUnit, xMin, rowType, yScaleType, comment, bookmarks };
}

////////////////////////////////////////////////////////////////////////////////
// What the user changed after the file was made, at its end (src/bb3/dlog/dlog_edits.h)

const EDITS_SIGNATURE = "EEZ-EDIT";
const EDITS_FOOTER_SIZE = 16;
const EDITS_SLOT_HEADER_SIZE = 12;
const EDITS_SLOT_SIZE = 4096;

export const EDIT_FIELD = {
    COMMENT: 1, BOOKMARKS_SIZE: 6, Y_HIDDEN: 47, Y_CUSTOM_COLOR: 48, Y_MEASUREMENTS: 49, VIEW_X_SPAN: 60, VIEW_X_END: 61,
    VIEW_OPTIONS: 62, VIEW_Y_AXIS: 63, MARKERS: 64, SPECTRUM: 65, VIEW_TRACES: 66, ANALYSIS: 67, VIEW_DRAWER: 68, EDIT_BOOKMARK: 69
};
// the bits of Y_MEASUREMENTS
export const MEASUREMENT = {
    MEAN: 1 << 0, RMS: 1 << 1, AC_RMS: 1 << 2, MAX: 1 << 3, MIN: 1 << 4, PEAK_TO_PEAK: 1 << 5, FREQUENCY: 1 << 11, INTEGRAL: 1 << 19
};
export const AXIS_MODE = { FULL: 0, AUTO: 1, GROW: 2, FIXED: 3 };

// The fields as [id, value], undefined: the file has no edits.
export function readEditFields(b) {
    const footer = b.length - EDITS_FOOTER_SIZE;
    if (footer < 0 || b.toString("latin1", footer + 8) !== EDITS_SIGNATURE) {
        return undefined;
    }
    const slotSize = b.readUInt32LE(footer);
    let newest = 0;
    let fields;
    for (const slot of [footer - 2 * slotSize, footer - slotSize]) {
        const number = b.readUInt32LE(slot + 4);
        const end = slot + EDITS_SLOT_HEADER_SIZE + b.readUInt32LE(slot + 8);
        if (number > newest && end <= slot + slotSize && zlib.crc32(b.subarray(slot + 4, end)) === b.readUInt32LE(slot)) {
            newest = number;
            fields = parseEditFields(b.subarray(slot + EDITS_SLOT_HEADER_SIZE, end));
        }
    }
    return fields;
}

export function parseEditFields(b) {
    const fields = [];
    for (let offset = 0; offset < b.length; offset += b.readUInt16LE(offset)) {
        fields.push([b.readUInt8(offset + 2), b.subarray(offset + 3, offset + b.readUInt16LE(offset))]);
    }
    return fields;
}

// The main ones by their names, undefined: there are no edits. columns: by the index from 1.
export function decodeEdits(fields) {
    if (!fields) {
        return undefined;
    }
    const edits = { columns: {}, axes: {}, bookmarks: undefined };
    const column = value => edits.columns[value.readUInt8(0)] ??= {};
    for (const [id, value] of fields) {
        if (id === EDIT_FIELD.COMMENT) {
            edits.comment = value.toString("utf8");
        } else if (id === EDIT_FIELD.BOOKMARKS_SIZE) {
            edits.bookmarks = [];
        } else if (id === EDIT_FIELD.EDIT_BOOKMARK) {
            edits.bookmarks.push({ row: value.readUInt32LE(0), text: value.toString("utf8", 4) });
        } else if (id === EDIT_FIELD.Y_HIDDEN) {
            column(value).isHidden = value.readUInt8(1) !== 0;
        } else if (id === EDIT_FIELD.Y_CUSTOM_COLOR) {
            column(value).color = value.toString("utf8", 1);
        } else if (id === EDIT_FIELD.Y_MEASUREMENTS) {
            column(value).measurements = value.readUInt32LE(1);
        } else if (id === EDIT_FIELD.VIEW_X_SPAN) {
            edits.xSpan = value.readDoubleLE(0);
        } else if (id === EDIT_FIELD.VIEW_X_END) {
            edits.xEnd = value.readDoubleLE(0);
        } else if (id === EDIT_FIELD.VIEW_OPTIONS) {
            const flags = value.readUInt8(0);
            edits.channelColors = (flags & 4) !== 0;
            edits.lanes = (flags & 8) !== 0;
            edits.measureMarkers = (flags & 16) !== 0;
        } else if (id === EDIT_FIELD.VIEW_Y_AXIS) {
            const flags = value.readUInt8(1);
            edits.axes[value.readUInt8(0)] = { mode: flags & 3, includeZero: (flags & 4) !== 0, min: value.readDoubleLE(2), max: value.readDoubleLE(10) };
        } else if (id === EDIT_FIELD.MARKERS) {
            const flags = value.readUInt8(0);
            const number = (flag, offset) => (flags & flag ? value.readDoubleLE(offset) : undefined);
            edits.markers = {
                isXShown: (flags & 1) !== 0, isYShown: (flags & 2) !== 0, column: value.readUInt16LE(1),
                x: [number(4, 3), number(8, 11)], y: [number(16, 19), number(32, 27)], selected: value.readUInt8(35)
            };
        } else if (id === EDIT_FIELD.SPECTRUM) {
            const flags = value.readUInt8(0);
            edits.spectrum = {
                isShown: (flags & 1) !== 0, isHarmonics: (flags & 2) !== 0, isLinearScale: (flags & 4) !== 0,
                isHarmonicsRange: (flags & 16) !== 0, thdOfTotal: (flags & 64) !== 0,
                window: value.readUInt8(1), method: value.readUInt8(2), iecValue: value.readUInt8(3), limitClass: value.readUInt8(5),
                column: value.readUInt16LE(6), voltageColumn: value.readUInt16LE(8), harmonics: value.readUInt16LE(10),
                fundamental: value.readDoubleLE(16), power: value.readDoubleLE(24), powerFactor: value.readDoubleLE(32)
            };
        } else if (id === EDIT_FIELD.ANALYSIS) {
            const flags = value.readUInt8(0);
            const range = (flag, offset) => (flags & flag ? [value.readDoubleLE(offset), value.readDoubleLE(offset + 8)] : undefined);
            edits.analysis = {
                time: range(1, 1), signalZoom: range(2, 17), spectrumZoom: range(4, 33), harmonicsZoom: range(8, 49),
                signalCursor: flags & 16 ? value.readDoubleLE(65) : undefined, spectrumCursor: flags & 32 ? value.readDoubleLE(73) : undefined,
                selectedHarmonic: value.readUInt16LE(81)
            };
        } else if (id === EDIT_FIELD.VIEW_TRACES) {
            edits.traces = Array.from({ length: value.length / 2 }, (_, i) => value.readUInt16LE(2 * i));
        } else if (id === EDIT_FIELD.VIEW_DRAWER) {
            const flags = value.readUInt8(0);
            edits.drawer = { isOpen: (flags & 1) !== 0, tab: flags >> 1 & 3, isAnalysisOpen: (flags & 8) !== 0, analysisTab: flags >> 4 & 1 };
        }
    }
    return edits;
}

export const readEdits = file => decodeEdits(readEditFields(fs.readFileSync(file)));

// The edits of the file are only these fields ([id, value]), as EEZ Studio writes a whole file.
export function writeEditFields(file, fields) {
    let b = fs.readFileSync(file);
    const footer = b.length - EDITS_FOOTER_SIZE;
    if (b.toString("latin1", footer + 8) === EDITS_SIGNATURE) {
        b = b.subarray(0, footer - 2 * b.readUInt32LE(footer));
    }
    const slots = Buffer.alloc(2 * EDITS_SLOT_SIZE);
    let end = EDITS_SLOT_HEADER_SIZE;
    for (const [id, value] of fields) {
        slots.writeUInt16LE(3 + value.length, end);
        slots.writeUInt8(id, end + 2);
        value.copy(slots, end + 3);
        end += 3 + value.length;
    }
    assert.ok(end <= EDITS_SLOT_SIZE);
    slots.writeUInt32LE(1, 4);
    slots.writeUInt32LE(end - EDITS_SLOT_HEADER_SIZE, 8);
    slots.writeUInt32LE(zlib.crc32(slots.subarray(4, end)), 0);
    const newFooter = Buffer.alloc(EDITS_FOOTER_SIZE);
    newFooter.writeUInt32LE(EDITS_SLOT_SIZE, 0);
    newFooter.write(EDITS_SIGNATURE, 8, "latin1");
    fs.writeFileSync(file, Buffer.concat([b, slots, newFooter]));
}

////////////////////////////////////////////////////////////////////////////////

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

// A copy of the file (real paths) that says this of its rows, ROW_TYPE_UNKNOWN: as a file that doesn't say it.
export function copyWithRowType(file, newFile, rowType) {
    const b = fs.readFileSync(file);
    for (let offset = 16; offset < b.readUInt32LE(12) && b.readUInt16LE(offset) >= 3; offset += b.readUInt16LE(offset)) {
        if (b.readUInt8(offset + 2) === FIELD_ID_X_ROW_TYPE) {
            b.writeUInt8(rowType, offset + 3);
            fs.writeFileSync(newFile, b);
            return;
        }
    }
    assert.fail(`${file} doesn't say what a row is`);
}
