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

// Two DCP405+ in series and in parallel (module-dcp405plus coupling.c): the
// leader in slot 1 is the coupled channel, the follower in slot 2 gets its
// share through the coupling fields; the outputs go through the simulated
// mainboard with the relays, so the measured values are those of the circuit.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";

const options = { slots: { 1: "dcp405plus", 2: "dcp405plus" }, simOnly: true };

async function channelValue(bb3, channel, query) {
    await bb3.write(`INST:SEL CH${channel}`);
    return bb3.queryFloat(query);
}

test("dcp405+ series: 80 V, the follower carries half", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SER");
    await bb3.write("INST:SEL CH1");
    assertNear(await bb3.queryFloat("VOLT? MAX"), 80, { abs: 1e-3 });
    assertNear(await bb3.queryFloat("CURR? MAX"), 5, { abs: 1e-3 });
    await bb3.write("VOLT 30");
    await bb3.write("CURR 1");
    await bb3.write("SIMU:LOAD 100");
    await bb3.write("OUTP ON");
    await sleep(500);
    assert.equal(await bb3.query("OUTP? (@101,201)"), "1,1");
    assertNear(await channelValue(bb3, 1, "MEAS:VOLT?"), 30, { abs: 0.05 });
    assertNear(await channelValue(bb3, 1, "MEAS:CURR?"), 0.3, { abs: 0.005 });
    assertNear(await channelValue(bb3, 2, "VOLT?"), 15, { abs: 1e-3 });
    assertNear(await channelValue(bb3, 2, "MEAS:VOLT?"), 15, { abs: 0.05 });
});

test("dcp405+ parallel: 10 A, the follower carries half", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");
    await bb3.write("INST:SEL CH1");
    assertNear(await bb3.queryFloat("CURR? MAX"), 10, { abs: 1e-3 });
    assertNear(await bb3.queryFloat("VOLT? MAX"), 40, { abs: 1e-3 });
    await bb3.write("VOLT 10");
    await bb3.write("CURR 8");
    await bb3.write("SIMU:LOAD 1");
    await bb3.write("OUTP ON");
    await sleep(500);
    assertNear(await channelValue(bb3, 1, "MEAS:CURR?"), 8, { abs: 0.05 });
    assertNear(await channelValue(bb3, 2, "CURR?"), 4, { abs: 1e-3 });
    assertNear(await channelValue(bb3, 2, "MEAS:CURR?"), 4, { abs: 0.05 });
});

test("dcp405+ pair: a trip switches both off, clearing clears both", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 10");
    await bb3.write("CURR 8");
    await bb3.write("SIMU:LOAD 1");
    await bb3.write("CURR:PROT:DEL 0");
    await bb3.write("CURR:PROT:STAT ON");
    await bb3.write("OUTP ON");
    await sleep(500);
    assert.equal(await bb3.query("OUTP? (@101,201)"), "0,0");
    assert.equal(await bb3.query("CURR:PROT:TRIP?"), "1");
    await bb3.write("OUTP:PROT:CLE");
    await sleep(200);
    assert.equal(await bb3.query("CURR:PROT:TRIP?"), "0");
    await bb3.write("CURR:PROT:STAT OFF");
    await bb3.write("OUTP ON");
    await sleep(200);
    assert.equal(await bb3.query("OUTP? (@101,201)"), "1,1");
});

test("dcp405+ pair: ~DIB_FAULT switches both off", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SER");
    await bb3.write("OUTP ON,(@101)");
    await sleep(200);
    assert.equal(await bb3.query("OUTP? (@101,201)"), "1,1");
    // as if a module of the pair pulled it
    await bb3.write("SIMU:DIBF ON");
    await sleep(200);
    assert.equal(await bb3.query("OUTP? (@101,201)"), "0,0");
    await bb3.write("SIMU:DIBF OFF");
});

test("dcp405+ pair: what the leader and the follower refuse", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SER");
    // the follower is driven by the leader
    await bb3.write("INST:SEL CH2");
    await bb3.expectError("VOLT 5", 312);
    const before = await bb3.queryFloat("VOLT?");
    await bb3.write('DEBU:MOD:FIEL 2,"u.set",7');
    await sleep(100);
    assertNear(await bb3.queryFloat("VOLT?"), before, { abs: 1e-3 });
    // the leader: the current range, remote sense in series
    await bb3.write("INST:SEL CH1");
    await bb3.expectError("SENS:CURR:RANG 0.05", 312);
    await bb3.expectError("VOLT:SENS:SOUR EXT", 312);
    assert.equal(await bb3.query("VOLT:SENS:SOUR?"), "0");
});

test("dcp405+ parallel: remote sense on the leader", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:SENS:SOUR EXT");
    assert.equal(await bb3.query("VOLT:SENS:SOUR?"), "1");
});

test("dcp405+ series: a step runs in both modules", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SER");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 10");
    await bb3.write("CURR 1");
    await bb3.write("SIMU:LOAD 100");
    await bb3.write("VOLT:TRIG 60");
    await bb3.write("CURR:TRIG 1");
    await bb3.write("VOLT:MODE STEP");
    await bb3.write("CURR:MODE STEP");
    await sleep(200);
    // the follower: the leader's modes, its share of the levels
    await bb3.write("INST:SEL CH2");
    assert.equal(await bb3.queryStr("VOLT:MODE?"), "STEP");
    assertNear(await channelValue(bb3, 2, "VOLT:TRIG?"), 30, { abs: 1e-3 });
    await bb3.write("INST:SEL CH1");
    await bb3.write("OUTP ON");
    await sleep(300);
    assertNear(await bb3.queryFloat("MEAS:VOLT?"), 10, { abs: 0.05 });
    await bb3.write("INIT");
    await sleep(500);
    assertNear(await channelValue(bb3, 1, "MEAS:VOLT?"), 60, { abs: 0.1 });
    assertNear(await channelValue(bb3, 2, "MEAS:VOLT?"), 30, { abs: 0.05 });
    assertNear(await channelValue(bb3, 2, "VOLT?"), 30, { abs: 1e-3 });
});

test("dcp405+ parallel: a list runs in both modules, the follower halved", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");
    await bb3.write("INST:SEL CH1");
    await bb3.write("SIMU:LOAD 1");
    await bb3.write("LIST:VOLT 5,10");
    await bb3.write("LIST:CURR 8,8");
    await bb3.write("LIST:DWEL 1.5");
    await bb3.write("LIST:COUN 1");
    await bb3.write("VOLT:MODE LIST");
    await bb3.write("CURR:MODE LIST");
    await bb3.write("OUTP ON");
    await bb3.write("INIT");
    await sleep(700);
    // 5 V into 1 ohm
    assertNear(await channelValue(bb3, 1, "MEAS:CURR?"), 5, { abs: 0.1 });
    assertNear(await channelValue(bb3, 2, "MEAS:CURR?"), 2.5, { abs: 0.1 });
    await sleep(1500);
    // 10 V wants 10 A, CC at 8 A
    assertNear(await channelValue(bb3, 1, "MEAS:CURR?"), 8, { abs: 0.1 });
    assertNear(await channelValue(bb3, 2, "MEAS:CURR?"), 4, { abs: 0.1 });
    await sleep(1500);
    // the list stop action of both: the output off
    assert.equal(await bb3.query("OUTP? (@101,201)"), "0,0");
});

test("dcp405+ parallel: the balancing", {
    ...options,
    // the follower's power stage outputs 0.5 V more than set
    env: { DCP405PLUS_SLOT2_U_OFFSET: "0.5" },
}, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");
    await bb3.write("INST:SEL CH1");
    // the offset is above the level of the HW OVP
    await bb3.write("VOLT:PROT:STAT OFF");
    await bb3.write("VOLT 4");
    await bb3.write("CURR 8");
    await bb3.write("SIMU:LOAD 10");
    await bb3.write("OUTP ON");
    await sleep(2000);
    // the follower would push its 4 A into the leader's down programmer,
    // it gets the average of the two currents instead
    const follower = await channelValue(bb3, 2, "MEAS:CURR?");
    const total = await channelValue(bb3, 1, "MEAS:CURR?");
    assert.ok(await channelValue(bb3, 2, "CURR?") < 1, "the follower's current is balanced");
    assertNear(total, 0.4, { abs: 0.05 });
    assert.ok(total - follower > -0.05, `the leader doesn't sink: ${total - follower} A`);
    // a new set value: the share comes back, then the balancing again
    await bb3.write("INST:SEL CH1");
    await bb3.write("CURR 6");
    await sleep(100);
    assertNear(await channelValue(bb3, 2, "CURR?"), 3, { abs: 1e-3 });
    await sleep(1500);
    assert.ok(await channelValue(bb3, 2, "CURR?") < 1, "balanced again");
});

test("dcp405+ pair: uncoupled, each module is on its own", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SER");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 60");
    await bb3.write("INST:COUP:TRAC NONE");
    assertNear(await channelValue(bb3, 1, "VOLT? MAX"), 40, { abs: 1e-3 });
    assertNear(await channelValue(bb3, 1, "VOLT?"), 0, { abs: 1e-3 });
    await bb3.write("INST:SEL CH2");
    await bb3.write("VOLT 5");
    assertNear(await bb3.queryFloat("VOLT?"), 5, { abs: 1e-3 });
});

test("dcp405+ pair: a profile recalls the coupling and the leader's settings", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 12");
    await bb3.write("CURR 9");
    await bb3.write("*SAV 1");
    await bb3.write("INST:COUP:TRAC NONE");
    await bb3.write("*RCL 1");
    // switched in the background
    for (let i = 0; i < 50 && (await bb3.queryStr("INST:COUP:TRAC?")) !== "PAR1_2"; i++) {
        await sleep(20);
    }
    assert.equal(await bb3.queryStr("INST:COUP:TRAC?"), "PAR1_2");
    assertNear(await channelValue(bb3, 1, "VOLT?"), 12, { abs: 1e-3 });
    assertNear(await channelValue(bb3, 1, "CURR?"), 9, { abs: 1e-3 });
    await sleep(200);
    assertNear(await channelValue(bb3, 2, "VOLT?"), 12, { abs: 1e-3 });
    assertNear(await channelValue(bb3, 2, "CURR?"), 4.5, { abs: 1e-3 });
});
