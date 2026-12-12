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

// The AC power of the modules (power_channels.cpp, platform::setAcPower): on
// while BB3+ runs with the power up and has a power channel, off in the
// standby. Seen in the debug log of the simulator.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";

const beforeStart = stateDir => {
    fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[debug_log]\n\tlevel=1\n");
};

// SYSTem:POWer ON is ignored so long after SYSTem:POWer OFF (MIN_POWER_UP_DELAY)
const MIN_POWER_UP_DELAY_MS = 5000;

const AC_POWER_ON = "AC power of the modules on";
const AC_POWER_OFF = "AC power of the modules off";

function acPowerRecords(bb3) {
    const dir = path.join(bb3.sim.stateDir, "storage", "Debug");
    const messages = [];
    for (const file of fs.readdirSync(dir).filter(name => name.endsWith(".jsonl")).sort()) {
        for (const line of fs.readFileSync(path.join(dir, file), "utf8").split("\n")) {
            if (line) {
                const record = JSON.parse(line);
                if (record.cat === "system" && (record.msg === AC_POWER_ON || record.msg === AC_POWER_OFF)) {
                    messages.push(record.msg);
                }
            }
        }
    }
    return messages;
}

// the debug log is written in the background
async function waitForAcPowerRecords(bb3, expected) {
    let messages = [];
    for (let i = 0; i < 40; i++) {
        messages = acPowerRecords(bb3);
        if (messages.length >= expected.length) {
            break;
        }
        await sleep(250);
    }
    assert.deepEqual(messages, expected);
}

test("ac power: on with a power channel, off in the standby", { slots: { 1: "dcp405plus" }, simOnly: true, beforeStart }, async bb3 => {
    await waitForAcPowerRecords(bb3, [AC_POWER_ON]);

    await bb3.write("SYST:POW OFF");
    await waitForAcPowerRecords(bb3, [AC_POWER_ON, AC_POWER_OFF]);

    await sleep(MIN_POWER_UP_DELAY_MS + 500);
    await bb3.write("SYST:POW ON");
    for (let i = 0; (await bb3.queryInt("SYST:POW?")) !== 1; i++) {
        assert.ok(i < 100, "SYST:POW ON");
        await sleep(100);
    }
    await waitForAcPowerRecords(bb3, [AC_POWER_ON, AC_POWER_OFF, AC_POWER_ON]);
});

test("ac power: stays off without a power channel", { slots: { 1: "mio168plus" }, simOnly: true, beforeStart }, async bb3 => {
    // longer than the soft start
    await sleep(2000);
    assert.deepEqual(acPowerRecords(bb3), []);
});
