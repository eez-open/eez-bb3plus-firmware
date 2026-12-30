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

// The files of the debug log (src/bb3/debug_log.cpp).

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";

const MB = 1024 * 1024;

function debugFolder(stateDir) {
    return path.join(stateDir, "storage", "Debug");
}

// files of this size, without writing them
function makeFiles(stateDir, names, size) {
    const folder = debugFolder(stateDir);
    fs.mkdirSync(folder, { recursive: true });
    for (const name of names) {
        fs.writeFileSync(path.join(folder, name), "");
        fs.truncateSync(path.join(folder, name), size);
    }
}

// the file of the session, once it is there
async function waitForNewFile(folder, oldNames) {
    for (const end = Date.now() + 5000; ; ) {
        const name = fs.readdirSync(folder).find(name => !oldNames.includes(name));
        if (name || Date.now() > end) {
            return name;
        }
        await sleep(50);
    }
}

const OLD_FILES = [
    "debug_20200101_000000.jsonl",
    "debug_20200101_000000_2.jsonl",
    "debug_20200101_000000_10.jsonl",
    "debug_20200102_000000.jsonl",
    "debug_20200103_000000.jsonl",
];
// not names of the debug log
const OTHER_FILES = ["debug_20200101_000000 (2).jsonl", "problem.jsonl"];

test(
    "debug log: the oldest files are deleted when they are over 1 GB together",
    { slots: {}, simOnly: true, beforeStart: stateDir => makeFiles(stateDir, [...OLD_FILES, ...OTHER_FILES], 300 * MB) },
    async bb3 => {
        const folder = debugFolder(bb3.sim.stateDir);
        const allFiles = [...OLD_FILES, ...OTHER_FILES];
        try {
            // nothing is deleted while the log is off
            assert.equal(await bb3.queryInt("DEBU:LOG:LEV?"), 0);
            assert.deepEqual(fs.readdirSync(folder).sort(), [...allFiles].sort());

            await bb3.write("DEBU:LOG:LEV 1");
            const newFile = await waitForNewFile(folder, allFiles);
            assert.match(newFile ?? "", /^debug_\d{8}_\d{6}\.jsonl$/);

            // three of 300 MB and the new one, up to 64 MB
            assert.deepEqual(fs.readdirSync(folder).sort(), [...OLD_FILES.slice(2), ...OTHER_FILES, newFile].sort());
        } finally {
            // the folder of the run is kept
            for (const name of allFiles) {
                fs.rmSync(path.join(folder, name), { force: true });
            }
        }
    }
);
