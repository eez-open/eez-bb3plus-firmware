#!/usr/bin/env node
/*
 * EEZ BB3+ module interface
 *
 * MIT License
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

// Prints the description of a firmware (bb3_firmware_info_t) in a .bin or .elf file:
//
//     node firmware-info.mjs [--json] [--version 0.2] FILE
//
// With --version the exit code is 1 if the firmware has another version, e.g. in the
// workflow of a release: node firmware-info.mjs --version "${GITHUB_REF_NAME#v}" x.bin
//
// Needs only Node.js 18 or newer.

import fs from "node:fs";
import { pathToFileURL } from "node:url";
import { parseArgs } from "node:util";

const MAGIC = Buffer.from([0x42, 0x42, 0x33, 0x2b, 0x46, 0x57, 0x49, 0x4e, 0x46, 0x4f, 0xe7, 0x2c, 0x91, 0x5a, 0x0d, 0x01]);
// BB3_FIRMWARE_INFO_MIN_SIZE, without the members that were added later
const MIN_SIZE = 108;
const MCU_OFFSET = 108;
const TARGETS = { 1: "module", 2: "sysmcu" };
// BB3_FIRMWARE_MCU of bb3-module.h
const MCUS = { 0x421: "STM32F446", 0x474: "STM32H503", 0x478: "STM32H523/533", 0x484: "STM32H562/563/573" };

// The description in the image (Buffer), null if there is none.
export function findFirmwareInfo(image) {
    for (let pos = image.indexOf(MAGIC); pos >= 0; pos = image.indexOf(MAGIC, pos + 1)) {
        if (pos + MIN_SIZE > image.length) {
            return null;
        }
        const target = TARGETS[image[pos + 18]];
        const size = image.readUInt16LE(pos + 16);
        if (size < MIN_SIZE || pos + size > image.length || !target) {
            continue;
        }
        const text = (offset, size) => image.subarray(pos + offset, pos + offset + size).toString("latin1").split("\0")[0];
        const version = image.readUInt16LE(pos + 24);
        return {
            target,
            moduleType: image.readUInt16LE(pos + 20),
            moduleRevision: image.readUInt16LE(pos + 22),
            version: `${version >> 8}.${version & 0xff}`,
            metadataVersion: image.readUInt16LE(pos + 26),
            name: text(28, 24),
            brand: text(52, 24),
            build: text(76, 32),
            // the device ID of the STM32, 0 - not known
            mcu: size >= MCU_OFFSET + 2 ? image.readUInt16LE(pos + MCU_OFFSET) : 0,
        };
    }
    return null;
}

// "Envox DCP405+ 0.1 (abc1234), revision 0x0001, STM32H503"
export function getInfoText(info) {
    let text = `${info.brand} ${info.name} ${info.version} (${info.build})`;
    if (info.target === "module") {
        text += `, revision 0x${info.moduleRevision.toString(16).padStart(4, "0").toUpperCase()}`;
    }
    if (info.mcu) {
        text += `, ${MCUS[info.mcu] ?? `MCU 0x${info.mcu.toString(16)}`}`;
    }
    return text;
}

function main() {
    const { values, positionals } = parseArgs({
        allowPositionals: true,
        options: { json: { type: "boolean", default: false }, version: { type: "string" } },
    });
    if (positionals.length !== 1) {
        console.error("usage: node firmware-info.mjs [--json] [--version VERSION] FILE (.bin or .elf)");
        process.exitCode = 2;
        return;
    }
    const info = findFirmwareInfo(fs.readFileSync(positionals[0]));
    if (!info) {
        console.error(`${positionals[0]}: no description`);
        process.exitCode = 1;
        return;
    }
    console.log(values.json ? JSON.stringify(info, null, 4) : getInfoText(info));
    if (values.version !== undefined && values.version !== info.version) {
        console.error(`the version is ${info.version}, not ${values.version}`);
        process.exitCode = 1;
    }
}

if (import.meta.url === pathToFileURL(process.argv[1]).href) {
    main();
}
