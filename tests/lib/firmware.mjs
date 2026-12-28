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

// Firmware files and module libraries for the tests of the firmware update.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

// the layout of the module assets this BB3+ knows (MODULE_METADATA_VERSION)
export const METADATA_VERSION = (() => {
    const header = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..", "..", "src", "bb3", "module", "module-metadata.h");
    const match = fs.readFileSync(header, "utf8").match(/MODULE_METADATA_VERSION = (\d+);/);
    assert.ok(match, `${header}: no MODULE_METADATA_VERSION`);
    return Number(match[1]);
})();

// BB3_FIRMWARE_INFO_MAGIC and bb3_firmware_info_t of bb3-module.h
const MAGIC = Buffer.from([0x42, 0x42, 0x33, 0x2b, 0x46, 0x57, 0x49, 0x4e, 0x46, 0x4f, 0xe7, 0x2c, 0x91, 0x5a, 0x0d, 0x01]);
// BB3_FIRMWARE_INFO_MIN_SIZE, without the member mcu
const INFO_SIZE = 108;
const REVISION_OFFSET = 22;
const METADATA_VERSION_OFFSET = 26;
const TARGET_MODULE = 1;
const TARGET_SYSMCU = 2;

export const DCP405PLUS = { target: TARGET_MODULE, type: 0x999a, name: "DCP405+" };
// the board r4B5
export const DCP405PLUS_H523 = { ...DCP405PLUS, revision: 0x0405, mcu: 0x478 };
export const MIO168PLUS = { target: TARGET_MODULE, type: 0x9999, name: "MIO168+" };
export const DEMO_PSU = { target: TARGET_MODULE, type: 0x999c, name: "Demo PSU" };
export const SYSMCU = { target: TARGET_SYSMCU, type: 0xffff, revision: 0xffff, version: 0x0003, metadata: 0, name: "SYSMCU" };

// without mcu a description of the size without it, as in older firmwares
function firmwareInfo({ target, type, revision = 1, version = 0x0102, metadata = METADATA_VERSION, name, brand = "Envox", build = "abc1234", mcu }) {
    const info = Buffer.alloc(mcu === undefined ? INFO_SIZE : INFO_SIZE + 2);
    MAGIC.copy(info);
    info.writeUInt16LE(info.length, 16);
    info[18] = target;
    info.writeUInt16LE(type, 20);
    info.writeUInt16LE(revision, REVISION_OFFSET);
    info.writeUInt16LE(version, 24);
    info.writeUInt16LE(metadata, METADATA_VERSION_OFFSET);
    info.write(name, 28);
    info.write(brand, 52);
    info.write(build, 76);
    if (mcu !== undefined) {
        info.writeUInt16LE(mcu, INFO_SIZE);
    }
    return info;
}

// A module firmware with the vector table of an application (checked in
// system_update.cpp) and the description (no description if info is null). The
// content has all byte values, also new lines, for the transfer over SCPI.
export function moduleFile(info) {
    const data = Buffer.from(Array.from({ length: 6000 }, (_, i) => i & 0xff));
    data.writeUInt32LE(0x20010000, 0);
    data.writeUInt32LE(0x08000201, 4);
    if (info) {
        firmwareInfo(info).copy(data, 1002);
    }
    return data;
}

// The same for SYSMCU.
export function sysmcuFile(info) {
    const data = Buffer.alloc(2048, 0x5a);
    data.writeUInt32LE(0x20009000, 0);
    data.writeUInt32LE(0x080008c1, 4);
    if (info) {
        firmwareInfo(info).copy(data, 512);
    }
    return data;
}

// The data as an Intel HEX file.
export function hexFile(data, address) {
    const record = (type, offset, bytes) => {
        const raw = Buffer.concat([Buffer.from([bytes.length, (offset >> 8) & 0xff, offset & 0xff, type]), bytes]);
        const sum = raw.reduce((a, b) => a + b, 0);
        return ":" + raw.toString("hex").toUpperCase() + (-sum & 0xff).toString(16).toUpperCase().padStart(2, "0");
    };
    const lines = [record(4, 0, Buffer.from([(address >>> 24) & 0xff, (address >>> 16) & 0xff]))];
    for (let pos = 0; pos < data.length; pos += 16) {
        lines.push(record(0, (address & 0xffff) + pos, data.subarray(pos, pos + 16)));
    }
    lines.push(record(1, 0, Buffer.alloc(0)));
    return lines.join("\n") + "\n";
}

// Reads the module library in the folder of the simulator: its data and where the
// description in it is.
function readLibrary(simulatorDir, name) {
    const fileName = fs.readdirSync(simulatorDir).find(file => file.startsWith(`module-${name}.`));
    const filePath = path.join(simulatorDir, fileName);
    const library = fs.readFileSync(filePath);

    const info = library.indexOf(MAGIC);
    assert.ok(info >= 0, `${fileName}: no description`);
    return { fileName, filePath, library, info };
}

// Changes the module library in the folder of the simulator to the firmware of
// another hardware revision of the module, e.g. 0x0405 for R4B5.
export function setLibraryRevision(simulatorDir, name, revision) {
    const { filePath, library, info } = readLibrary(simulatorDir, name);
    library.writeUInt16LE(revision, info + REVISION_OFFSET);
    fs.writeFileSync(filePath, library);
}

// Changes the module library in the folder of the simulator as if it was built
// for another BB3+: the layout of its assets is another one. The assets stay as
// they are, or with garbage they can't be read at all.
export function makeLibraryIncompatible(simulatorDir, name, { garbage = false, metadataVersion = METADATA_VERSION + 1 } = {}) {
    const { fileName, filePath, library, info } = readLibrary(simulatorDir, name);
    library.writeUInt16LE(metadataVersion, info + METADATA_VERSION_OFFSET);

    if (garbage) {
        // the header "~eez" of the assets, version 3
        const assets = library.indexOf(Buffer.from([0x7e, 0x65, 0x65, 0x7a, 3]));
        assert.ok(assets >= 0, `${fileName}: no assets`);
        library.fill(0xa5, assets, assets + 4096);
    }

    fs.writeFileSync(filePath, library);
}
