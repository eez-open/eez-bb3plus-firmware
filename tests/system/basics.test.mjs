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

// Basic checks of BB3+ with two DCP405+ modules, the layout of the coupling
// tests: identification, slots, the power channels and SCPI errors.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";

const slots = { 1: "dcp405plus", 2: "dcp405plus" };

// Runs the checks again until they pass: the state a command leads to is
// reached some time after the command returns.
async function eventually(checks, timeoutMs = 2000) {
    const end = performance.now() + timeoutMs;
    for (;;) {
        try {
            await checks();
            return;
        } catch (error) {
            if (!(error instanceof assert.AssertionError) || performance.now() >= end) {
                throw error;
            }
        }
        await sleep(10);
    }
}

test("identification", { slots }, async bb3 => {
    const [manufacturer, model] = (await bb3.query("*IDN?")).split(",");
    assert.equal(manufacturer, "Envox");
    assert.match(model, /^EEZ BB3\+/);
});

test("slot models", { slots }, async bb3 => {
    assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 1"), "DCP405+");
    assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 2"), "DCP405+");
    assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 3"), "");
});

test("channels are independent", { slots }, async bb3 => {
    // in the simulator each slot has its own copy of the module library
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 5");
    await bb3.write("INST:SEL CH2");
    await bb3.write("VOLT 7");
    await bb3.write("INST:SEL CH1");
    assertNear(await bb3.queryFloat("VOLT?"), 5);
    await bb3.write("INST:SEL CH2");
    assertNear(await bb3.queryFloat("VOLT?"), 7);
});

test("out of range value is refused", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 5");
    await bb3.expectError("VOLT 100", -222);
    assertNear(await bb3.queryFloat("VOLT?"), 5);
});

test("undefined header", { slots }, async bb3 => {
    await bb3.expectError("NO:SUCH:COMMand", -113);
    assert.deepEqual(await bb3.errors(), []);
});

test("screenshot", { slots }, async bb3 => {
    const image = await bb3.screenshot();
    assert.deepEqual([...image.subarray(0, 3)], [0xff, 0xd8, 0xff]); // JPEG
    // the size is in the SOF0 segment: FFC0, length, precision, height, width
    const sof = image.indexOf(Buffer.from([0xff, 0xc0]));
    assert.ok(sof >= 0, "no SOF0 segment");
    const height = image.readUInt16BE(sof + 5);
    const width = image.readUInt16BE(sof + 7);
    assert.deepEqual([width, height], [800, 480]);
});

for (const [load, mode, voltage, current] of [
    [10, "CV", 5, 0.5], // 5 V across 10 ohm: 0.5 A, below the 1 A limit
    [2, "CC", 2, 1], // 5 V across 2 ohm would be 2.5 A: limited to 1 A
]) {
    test(`simulated load ${load} ohm`, { slots, simOnly: true }, async bb3 => {
        await bb3.write("INST:SEL CH1");
        await bb3.write("VOLT 5");
        await bb3.write("CURR 1");
        await bb3.write(`SIMU:LOAD ${load}`);
        await bb3.write("OUTP ON");
        // the module turns the output on at the next sync pulse and then ramps
        // the voltage and the current up: for some milliseconds the mode is CV
        await eventually(async () => {
            assert.equal(await bb3.queryStr("OUTP:MODE?"), mode);
            assertNear(await bb3.queryFloat("MEAS:VOLT?"), voltage, { abs: 0.01 });
            assertNear(await bb3.queryFloat("MEAS:CURR?"), current, { abs: 0.01 });
        });
    });
}
