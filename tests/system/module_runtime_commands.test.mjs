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

// The runtime commands (INITiate, ABORt, *RST, *STB?, ...) go to every module,
// also to one without SCPI commands of its own (Custom 1): BB3+ takes the max.
// message size from its metadata too, otherwise each request was refused with
// -223 "Too much data" and INITiate failed for all the modules.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";

const options = {
    slots: { 1: "dcp405plus", 2: "custom1" },
    simOnly: true,
    // the module commands BB3+ sends are in the debug log (level 3)
    beforeStart: stateDir => {
        fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[debug_log]\n\tlevel=3\n");
    }
};

function failedModuleCommands(bb3, slot) {
    const dir = path.join(bb3.sim.stateDir, "storage", "Debug");
    const records = [];
    for (const file of fs.readdirSync(dir).filter(name => name.endsWith(".jsonl")).sort()) {
        for (const line of fs.readFileSync(path.join(dir, file), "utf8").split("\n")) {
            if (line) {
                const record = JSON.parse(line);
                if (record.cat === "module" && record.type === "scpi-client" && record.slot === slot && record.err !== 0) {
                    records.push(`${record.cmd}: ${record.err}`);
                }
            }
        }
    }
    return records;
}

test("a module without SCPI commands of its own gets the runtime commands", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("VOLT:MODE FUNC");
    await bb3.write("CURR:MODE FUNC");
    await bb3.write("INIT");
    assert.equal(await bb3.queryInt("OUTP?"), 1);

    await bb3.write("ABOR");
    await bb3.write("*RST");
    assert.deepEqual(await bb3.errors(), []);

    // the debug log is written in the background
    await sleep(500);
    assert.deepEqual(failedModuleCommands(bb3, 2), []);
});
