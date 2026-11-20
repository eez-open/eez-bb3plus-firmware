#!/usr/bin/env node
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
const SIZE = 108;
const TARGETS = { 1: "module", 2: "sysmcu" };

// The description in the image (Buffer), null if there is none.
export function findFirmwareInfo(image) {
    for (let pos = image.indexOf(MAGIC); pos >= 0; pos = image.indexOf(MAGIC, pos + 1)) {
        if (pos + SIZE > image.length) {
            return null;
        }
        const target = TARGETS[image[pos + 18]];
        if (image.readUInt16LE(pos + 16) < SIZE || !target) {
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
        };
    }
    return null;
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
    console.log(values.json ? JSON.stringify(info, null, 4) : `${info.brand} ${info.name} ${info.version} (${info.build})`);
    if (values.version !== undefined && values.version !== info.version) {
        console.error(`the version is ${info.version}, not ${values.version}`);
        process.exitCode = 1;
    }
}

if (import.meta.url === pathToFileURL(process.argv[1]).href) {
    main();
}
