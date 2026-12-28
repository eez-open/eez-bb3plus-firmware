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

// Split rails (src/bb3/coupling/coupling.h): the outputs of slots 1 and 2 are
// both on or both off, whatever switches one of them.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { USER_SWITCH_4, touchWindow, waitForGui } from "../lib/gui.mjs";

const slots = { 1: "dcp405plus", 2: "dcp405plus" };
const options = { slots, simOnly: true };

const outputs = bb3 => bb3.query("OUTP? (@101,201)");

// an output that its module switches takes the other one with it a moment later
async function waitForOutputs(bb3, expected) {
    let state;
    for (let i = 0; i < 50; i++) {
        state = await outputs(bb3);
        if (state === expected) {
            break;
        }
        await sleep(10);
    }
    assert.equal(state, expected);
}

// longer than BB3+ waits before it switches off the outputs that are different
async function assertOutputsStay(bb3, expected) {
    for (let i = 0; i < 5; i++) {
        await sleep(100);
        assert.equal(await outputs(bb3), expected);
    }
}

test("split rails: OUTP of one of the channels switches both", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SRA");
    for (const [on, off] of [["(@101)", "(@201)"], ["(@201)", "(@101)"], ["(@101,201)", "(@101,201)"]]) {
        await bb3.write(`OUTP ON,${on}`);
        assert.equal(await outputs(bb3), "1,1", `on by ${on}`);
        await assertOutputsStay(bb3, "1,1");
        await bb3.write(`OUTP OFF,${off}`);
        assert.equal(await outputs(bb3), "0,0", `off by ${off}`);
    }
    // of the selected channel
    await bb3.write("INST:SEL CH2");
    await bb3.write("OUTP ON");
    assert.equal(await outputs(bb3), "1,1");
    assert.deepEqual(await bb3.errors(), []);

    // uncoupled, each on its own
    await bb3.write("INST:COUP:TRAC NONE");
    await bb3.write("OUTP ON,(@201)");
    await assertOutputsStay(bb3, "0,1");
});

test("split rails: switched fast, the outputs are as switched last", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SRA");
    for (let i = 0; i < 20; i++) {
        await bb3.write("OUTP OFF,(@101)");
        await bb3.write("OUTP ON,(@201)");
        assert.equal(await outputs(bb3), "1,1");
    }
    await assertOutputsStay(bb3, "1,1");
});

test("split rails: a wrong parameter changes nothing", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SRA");
    await bb3.write("OUTP ON,(@101)");
    await bb3.expectError("OUTP FOO,(@101)", -104);
    await assertOutputsStay(bb3, "1,1");
});

test("split rails: a tripped output takes the other one with it, none goes on until it is cleared", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SRA");
    for (const [tripped, other] of [[1, 2], [2, 1]]) {
        await bb3.write("OUTP ON,(@101)");
        await bb3.write(`INST:SEL CH${tripped}`);
        await bb3.write("VOLT 10");
        await bb3.write("CURR 1");
        await bb3.write("SIMU:LOAD 1");
        await bb3.write("CURR:PROT:DEL 0");
        await bb3.write("CURR:PROT:STAT ON");
        await waitForOutputs(bb3, "0,0");
        assert.equal(await bb3.query("CURR:PROT:TRIP?"), "1");

        // refused by the tripped one, whichever is first
        for (const channels of [`(@${tripped}01)`, `(@${other}01)`, "(@101,201)", "(@201,101)"]) {
            await bb3.expectError(`OUTP ON,${channels}`, 201);
            assert.equal(await outputs(bb3), "0,0", channels);
        }
        await assertOutputsStay(bb3, "0,0");

        await bb3.write("CURR:PROT:STAT OFF");
        await bb3.write(`OUTP:PROT:CLE (@${tripped}01)`);
        await bb3.write(`OUTP ON,(@${other}01)`);
        assert.equal(await outputs(bb3), "1,1");
    }
});

test("split rails: the output switched on a module page", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SRA");
    await bb3.write('DEBU:MOD:FIEL 2,"output_enable",1');
    await waitForOutputs(bb3, "1,1");
    await assertOutputsStay(bb3, "1,1");
    await bb3.write('DEBU:MOD:FIEL 1,"output_enable",0');
    await waitForOutputs(bb3, "0,0");
    // other settings stay independent
    await bb3.write('DEBU:MOD:FIEL 1,"u.set",7');
    await sleep(100);
    await bb3.write("INST:SEL CH2");
    assert.equal(await bb3.queryFloat("VOLT?"), 0);
});

test("split rails: the user switch", {
    ...options,
    // the action "Output enable" on user switch 4 (persist_conf::USER_SWITCH_ACTION_OUTPUT_ENABLE)
    beforeStart: stateDir => fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[user_switch]\n\taction4=8\n")
}, async bb3 => {
    await bb3.write("INST:COUP:TRAC SRA");
    await waitForGui(bb3);
    await touchWindow(bb3, USER_SWITCH_4);
    await waitForOutputs(bb3, "1,1");
    await assertOutputsStay(bb3, "1,1");
    await touchWindow(bb3, USER_SWITCH_4);
    await waitForOutputs(bb3, "0,0");
    assert.deepEqual(await bb3.errors(), []);
});

test("split rails: a step of one of them switches both", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SRA");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:TRIG 5");
    await bb3.write("CURR:TRIG 1");
    await bb3.write("VOLT:MODE STEP");
    await bb3.write("CURR:MODE STEP");
    await bb3.write("INIT");
    assert.equal(await outputs(bb3), "1,1");
    await assertOutputsStay(bb3, "1,1");

    await bb3.write("OUTP:TRIG OFF");
    await bb3.write("INIT");
    assert.equal(await outputs(bb3), "0,0");
    await assertOutputsStay(bb3, "0,0");
    // the step waits for the output
    await bb3.write("ABOR");

    // waits for the trigger: neither can be switched on by the user
    await bb3.write("OUTP:TRIG ON");
    await bb3.write("TRIG:SOUR BUS");
    await bb3.write("INIT");
    await bb3.expectError("OUTP ON,(@201)", 308);
    await assertOutputsStay(bb3, "0,0");
    await bb3.write("*TRG");
    assert.equal(await outputs(bb3), "1,1");
    assert.deepEqual(await bb3.errors(), []);
});

test("split rails: the end and the abort of a list of one of them", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SRA");
    await bb3.write("INST:SEL CH2");
    await bb3.write("LIST:VOLT 5,10");
    await bb3.write("LIST:CURR 1");
    await bb3.write("LIST:DWEL 0.4");
    await bb3.write("LIST:COUN 1");
    await bb3.write("VOLT:MODE LIST");
    await bb3.write("CURR:MODE LIST");
    await bb3.write("INIT");
    assert.equal(await outputs(bb3), "1,1");
    await sleep(400);
    assert.equal(await outputs(bb3), "1,1");
    await sleep(600);
    await waitForOutputs(bb3, "0,0");

    await bb3.write("INIT");
    assert.equal(await outputs(bb3), "1,1");
    await bb3.write("ABOR");
    await waitForOutputs(bb3, "0,0");
    assert.deepEqual(await bb3.errors(), []);
});

test("split rails: one of them is tracked with the channel of slot 4", { slots: { ...slots, 4: "dcp405plus" }, simOnly: true }, async bb3 => {
    await bb3.write("INST:COUP:TRAC SRA");
    await bb3.write("OUTP:TRAC (@101,401)");
    for (const channel of [101, 201, 401]) {
        await bb3.write(`OUTP ON,(@${channel})`);
        assert.equal(await bb3.query("OUTP? (@101,201,401)"), "1,1,1", `on by ${channel}`);
        await assertOutputsStay(bb3, "1,1");
        await bb3.write(`OUTP OFF,(@${channel})`);
        assert.equal(await bb3.query("OUTP? (@101,201,401)"), "0,0,0", `off by ${channel}`);
    }
    // the page of the tracked channel that is not in the split rails
    await bb3.write('DEBU:MOD:FIEL 4,"output_enable",1');
    await waitForOutputs(bb3, "1,1");
    assert.equal(await bb3.query("OUTP? (@401)"), "1");
    await assertOutputsStay(bb3, "1,1");
    assert.deepEqual(await bb3.errors(), []);
});

test("split rails: two demo PSUs", { slots: { 1: "demo-psu", 2: "demo-psu" }, simOnly: true }, async bb3 => {
    await bb3.write("INST:COUP:TRAC SRA");
    await bb3.write("OUTP ON,(@201)");
    assert.equal(await outputs(bb3), "1,1");
    await assertOutputsStay(bb3, "1,1");
    await bb3.write("OUTP OFF,(@101)");
    assert.equal(await outputs(bb3), "0,0");
    assert.deepEqual(await bb3.errors(), []);
});
