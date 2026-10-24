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

// The status reporting: the PON bit and the errors of the power up test for
// the remote interfaces, MAV in *STB?, error codes the modules return.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { Scpi, test } from "../lib/bb3test.mjs";

const slots = { 1: "dcp405plus" };

const ESR_PON = 128;
const STB_MAV = 16;

// the power up is not possible for this long after the power down
// (MIN_POWER_UP_DELAY)
const MIN_POWER_UP_DELAY_MS = 5000;

test("the first client after the power up gets PON", { slots, simOnly: true }, async bb3 => {
    assert.equal((await bb3.queryInt("*ESR?")) & ESR_PON, ESR_PON);
    // *ESR? clears it
    assert.equal((await bb3.queryInt("*ESR?")) & ESR_PON, 0);
});

test("PON only once after a power up", { slots, simOnly: true }, async bb3 => {
    assert.equal((await bb3.queryInt("*ESR?")) & ESR_PON, ESR_PON);
    // one client at a time: the next one is accepted when this one is gone
    bb3.close();
    const second = await Scpi.connect("127.0.0.1", bb3.sim.scpiPort);
    try {
        assert.equal((await second.queryInt("*ESR?")) & ESR_PON, 0);
    } finally {
        // the test ends the simulator over the closed connection otherwise
        second._send("SIMU:EXIT\n");
        second.close();
    }
});

test("PON after the power up from standby", { slots, simOnly: true }, async bb3 => {
    await bb3.queryInt("*ESR?");
    await bb3.write("SYST:POW OFF");
    await sleep(MIN_POWER_UP_DELAY_MS + 500);
    await bb3.write("SYST:POW ON");
    for (let i = 0; (await bb3.queryInt("SYST:POW?")) !== 1; i++) {
        assert.ok(i < 50, "no power up");
        await sleep(100);
    }
    assert.equal((await bb3.queryInt("*ESR?")) & ESR_PON, ESR_PON);
});

test("the errors of the power up test are in the error queue", {
    // no power channels: the start of the test waits for them with
    // INSTrument:SELect and reads the error queue after each -240, which
    // would take the -250 out of it
    slots: {},
    simOnly: true,
    // a file in place of a standard folder of the storage: the storage test
    // fails (-250)
    beforeStart: stateDir => fs.writeFileSync(path.join(stateDir, "storage", "Updates"), ""),
}, async bb3 => {
    assert.deepEqual(bb3.sim.powerOnErrors.map(([code]) => code), [-250]);
    assert.deepEqual(await bb3.errors(), [[-250, "Mass storage error"]]);
});

test("MAV is set while the response of the message is not sent", { slots }, async bb3 => {
    // a query before: its response is sent
    await bb3.query("*IDN?");
    assert.equal((await bb3.queryInt("*STB?")) & STB_MAV, 0);
    // the response of *IDN? is in the output when *STB? is executed
    const answer = await bb3.query("*IDN?;*STB?");
    const stb = parseInt(answer.slice(answer.lastIndexOf(";") + 1));
    assert.equal(stb & STB_MAV, STB_MAV);
});

test("INITiate while the list runs: Init ignored", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("LIST:VOLT 1,2");
    await bb3.write("LIST:CURR 0.1");
    await bb3.write("LIST:DWEL 10");
    await bb3.write("VOLT:MODE LIST");
    await bb3.write("CURR:MODE LIST");
    await bb3.write("TRIG:SOUR IMM");
    // the list runs (20 s)
    await bb3.write("INIT");
    await sleep(500);
    const err = await bb3.expectError("INIT", -213);
    assert.equal(err.errors[0][1], "Init ignored");
    await bb3.write("ABOR");
});

test("a pin of another function gives 315, not the standard -230", { slots, simOnly: true }, async bb3 => {
    await bb3.write("SYST:DIG:PIN1:FUNC NONE");
    try {
        const err = await bb3.expectError("SYST:DIG:INP:DATA? 1", 315);
        assert.equal(err.errors[0][1], "Digital pin function mismatch");
    } finally {
        await bb3.write("SYST:DIG:PIN1:FUNC DINP");
    }
});
