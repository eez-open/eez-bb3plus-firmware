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

// Module actions: the native actions of a module project, which the module
// firmware runs (on_action in modules/interface/bb3-module.h). The Clear
// protection buttons of the Demo PSU and the DCP405+ settings pages run the
// module action clear_protection.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { openSlotSettings, touch, waitForNoToast, waitForToast } from "../lib/gui.mjs";

// display coordinates of the Clear protection button of the module settings
// page (slot_settings)
const DEMO_PSU_CLEAR_PROTECTION = [400, 267];
const DCP405PLUS_CLEAR_PROTECTION = [200, 72];
// and of the button of the message
const FAULT_CONFIRM = [400, 145];

// the module messages are in the debug log at the module level (3)
const options = {
    simOnly: true,
    beforeStart: stateDir => {
        fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[debug_log]\n\tlevel=3\n");
    }
};

async function waitFor(condition, timeoutMs = 5000) {
    const start = Date.now();
    while (!(await condition())) {
        if (Date.now() - start > timeoutMs) {
            return false;
        }
        await sleep(100);
    }
    return true;
}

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

function actionMessages(bb3) {
    return debugLog(bb3, "module")
        .filter(record => typeof record.msg === "string" && record.msg.startsWith("action "))
        .map(record => `${record.slot} ${record.msg}`);
}

// The message of the tripped protection is above the pages until it is confirmed
async function confirmFault(bb3) {
    await waitForToast(bb3, "the tripped protection");
    // it slides in, the touches meanwhile are lost
    await sleep(500);
    await touch(bb3, FAULT_CONFIRM);
    await waitForNoToast(bb3);
}

function assertNoFlowErrors(bb3) {
    assert.deepEqual(debugLog(bb3, "module").filter(record => record.type === "flow"), []);
}

test("module action: the Clear protection button of the Demo PSU", { ...options, slots: { 1: "demo-psu" } }, async bb3 => {
    // OCP trips after its delay in CC: 10 V on 1 ohm is above the 0.5 A limit
    await bb3.write("INST:SEL CH1");
    await bb3.write("SIMU:LOAD 1");
    await bb3.write("CURR 0.5");
    await bb3.write("VOLT 10");
    await bb3.write("CURR:PROT:STAT ON");
    await bb3.write("OUTP ON");
    assert.ok(await waitFor(async () => (await bb3.queryInt("CURR:PROT:TRIP?")) === 1), "OCP didn't trip");
    assert.equal(await bb3.queryInt("OUTP?"), 0);
    await bb3.expectError("OUTP ON", 201); // cannot execute before clearing the protection

    await confirmFault(bb3);
    await openSlotSettings(bb3, 1);
    await touch(bb3, DEMO_PSU_CLEAR_PROTECTION);

    assert.ok(await waitFor(async () => (await bb3.queryInt("CURR:PROT:TRIP?")) === 0), "OCP not cleared");
    await bb3.write("SIMU:LOAD 100");
    await bb3.write("OUTP ON");
    assert.equal(await bb3.queryInt("OUTP?"), 1);

    // one action from a widget outside a list
    assert.deepEqual(actionMessages(bb3), ["1 action clear_protection, index -1"]);
    assertNoFlowErrors(bb3);
});

test("module action: the Clear protection button of the DCP405+", { ...options, slots: { 1: "dcp405plus" } }, async bb3 => {
    // OTP trips after its delay, then the module cools down
    await bb3.write("INST:SEL CH1");
    await bb3.write("SIMU:LOAD 100");
    await bb3.write("VOLT 5");
    await bb3.write("OUTP ON");
    await bb3.write("SYST:TEMP:PROT 50,(@101)");
    await bb3.write("SYST:TEMP:PROT:DEL 0.5,(@101)");
    await bb3.write("SIMU:TEMP 55,(@101)");
    assert.ok(await waitFor(async () => (await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@101)")) === 1), "OTP didn't trip");
    await bb3.write("SIMU:TEMP 25,(@101)");

    await confirmFault(bb3);
    await openSlotSettings(bb3, 1);
    await touch(bb3, DCP405PLUS_CLEAR_PROTECTION);

    assert.ok(await waitFor(async () => (await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@101)")) === 0), "OTP not cleared");
    assert.deepEqual(actionMessages(bb3), ["1 action clear_protection, index -1"]);
    assertNoFlowErrors(bb3);
});
