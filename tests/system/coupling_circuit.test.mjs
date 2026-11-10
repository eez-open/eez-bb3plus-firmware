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

// The simulated mainboard (src/bb3/platform/simulator/board.cpp): the
// coupling relays switched directly with SIMUlator:RELay, without the
// coupling service, and the outputs of two DCP405+ through them. The
// modules are not coupled here (no leader and follower): each one regulates
// its own power stage, and the circuit decides who gives what.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";

const slots = { 1: "dcp405plus", 2: "dcp405plus" };
const options = { slots, simOnly: true };

// Sets the channel (1 or 2) and switches its output on.
async function setOutput(bb3, channel, { voltage, current, load }) {
    await bb3.write(`INST:SEL CH${channel}`);
    await bb3.write(`VOLT ${voltage}`);
    await bb3.write(`CURR ${current}`);
    if (load !== undefined) {
        await bb3.write(`SIMU:LOAD ${load}`);
    }
    await bb3.write("OUTP ON");
}

// The measured values of the channel, after the readings of the new state
// have come in.
async function measure(bb3, channel) {
    await bb3.write(`INST:SEL CH${channel}`);
    return {
        u: await bb3.queryFloat("MEAS:VOLT?"),
        i: await bb3.queryFloat("MEAS:CURR?"),
        mode: await bb3.queryStr("OUTP:MODE?"),
    };
}

async function settle() {
    await sleep(100);
}

test("relays: none at the start, switched and read back", options, async bb3 => {
    assert.equal(await bb3.query("SIMU:REL?"), "NONE");
    await bb3.write("SIMU:REL SER");
    assert.equal(await bb3.query("SIMU:REL?"), "SER");
    await bb3.write("SIMU:REL PAR,CGND");
    assert.equal(await bb3.query("SIMU:REL?"), "CGND,PAR");
    await bb3.write("SIMU:REL NONE");
    assert.equal(await bb3.query("SIMU:REL?"), "NONE");
});

for (const relays of ["SER,PAR", "SER,CGND", "CGND,SRA", "SER,PAR3", "PAR,PAR3"]) {
    test(`relays: ${relays} is refused`, options, async bb3 => {
        await bb3.write("SIMU:REL SRA");
        await bb3.expectError(`SIMU:REL ${relays}`, -221);
        assert.equal(await bb3.query("SIMU:REL?"), "SRA");
    });
}

test("relays: unknown relay", options, async bb3 => {
    await bb3.expectError("SIMU:REL K9", -224);
});

test("uncoupled: each module drives its own load", options, async bb3 => {
    await setOutput(bb3, 1, { voltage: 5, current: 1, load: 10 });
    await setOutput(bb3, 2, { voltage: 7, current: 1, load: 20 });
    await settle();
    const ch1 = await measure(bb3, 1);
    const ch2 = await measure(bb3, 2);
    assertNear(ch1.u, 5, { abs: 0.01 });
    assertNear(ch1.i, 0.5, { abs: 0.01 });
    assertNear(ch2.u, 7, { abs: 0.01 });
    assertNear(ch2.i, 0.35, { abs: 0.01 });
});

test("series: the stack drives the load on the CH1 terminals", options, async bb3 => {
    await setOutput(bb3, 1, { voltage: 10, current: 3, load: 10 });
    await setOutput(bb3, 2, { voltage: 10, current: 3, load: 10 });
    await bb3.write("SIMU:REL SER");
    await settle();
    // 20 V across 10 ohm; the CH2 load is on its open positive terminal
    for (const channel of [1, 2]) {
        const m = await measure(bb3, channel);
        assert.equal(m.mode, "CV", `CH${channel}`);
        assertNear(m.u, 10, { abs: 0.02 });
        assertNear(m.i, 2, { abs: 0.02 });
    }
});

test("series: the lower current limit sets the current", options, async bb3 => {
    await setOutput(bb3, 1, { voltage: 10, current: 1, load: 10 });
    await setOutput(bb3, 2, { voltage: 10, current: 3 });
    await bb3.write("SIMU:REL SER");
    await settle();
    // 1 A through 10 ohm is 10 V: all of it from CH2, CH1 limits at 0 V
    const ch1 = await measure(bb3, 1);
    const ch2 = await measure(bb3, 2);
    assert.equal(ch1.mode, "CC");
    assert.equal(ch2.mode, "CV");
    assertNear(ch1.i, 1, { abs: 0.02 });
    assertNear(ch2.i, 1, { abs: 0.02 });
    assertNear(ch1.u, 0, { abs: 0.05 });
    assertNear(ch2.u, 10, { abs: 0.02 });
});

test("series: an output off conducts through its reverse diode", options, async bb3 => {
    await setOutput(bb3, 1, { voltage: 10, current: 3, load: 10 });
    await bb3.write("SIMU:REL SER");
    await settle();
    // 10 V - 0.6 V across 10 ohm
    const ch1 = await measure(bb3, 1);
    assertNear(ch1.i, 0.94, { abs: 0.02 });
});

test("parallel: equal set values share the current", options, async bb3 => {
    await setOutput(bb3, 1, { voltage: 10, current: 1.5, load: 5 });
    await setOutput(bb3, 2, { voltage: 10, current: 1.5 });
    await bb3.write("SIMU:REL PAR");
    await settle();
    // 2 A in 5 ohm
    for (const channel of [1, 2]) {
        const m = await measure(bb3, channel);
        assert.equal(m.mode, "CV", `CH${channel}`);
        assertNear(m.u, 10, { abs: 0.02 });
        assertNear(m.i, 1, { abs: 0.05 });
    }
});

test("parallel: the higher voltage gives its current limit, the other the rest", options, async bb3 => {
    await setOutput(bb3, 1, { voltage: 10.1, current: 1.5, load: 5 });
    await setOutput(bb3, 2, { voltage: 10, current: 1.5 });
    await bb3.write("SIMU:REL PAR");
    await settle();
    const ch1 = await measure(bb3, 1);
    const ch2 = await measure(bb3, 2);
    assert.equal(ch1.mode, "CC");
    assert.equal(ch2.mode, "CV");
    assertNear(ch1.i, 1.5, { abs: 0.02 });
    assertNear(ch2.i, 0.5, { abs: 0.02 });
    assertNear(ch2.u, 10, { abs: 0.02 });
});

test("parallel: the lower voltage sinks with its down programmer", options, async bb3 => {
    await setOutput(bb3, 1, { voltage: 12, current: 3, load: 100 });
    await setOutput(bb3, 2, { voltage: 10, current: 3 });
    await bb3.write("SIMU:REL PAR");
    await settle();
    const ch1 = await measure(bb3, 1);
    const ch2 = await measure(bb3, 2);
    // CH2 sinks its 1 A at most, CH1 gives that and the 0.12 A of the load
    assertNear(ch1.u, 12, { abs: 0.02 });
    assertNear(ch1.i, 1.12, { abs: 0.03 });
    assert.equal(ch1.mode, "CV");
    assert.notEqual(ch2.mode, "CV");
});

test("parallel: an output off sinks with its down programmer", options, async bb3 => {
    await setOutput(bb3, 1, { voltage: 10, current: 3, load: 100 });
    await bb3.write("SIMU:REL PAR");
    await settle();
    // the down programmer of CH2 is on also with its output off: it sinks its
    // 1 A at most, CH1 gives that and the 0.1 A of the load
    const ch1 = await measure(bb3, 1);
    const ch2 = await measure(bb3, 2);
    assertNear(ch1.u, 10, { abs: 0.02 });
    assertNear(ch1.i, 1.1, { abs: 0.03 });
    assertNear(ch2.u, 10, { abs: 0.02 });
    assertNear(ch2.i, -1, { abs: 0.02 });
});

for (const relays of ["CGND", "SRA"]) {
    test(`${relays}: the channels stay independent`, options, async bb3 => {
        await setOutput(bb3, 1, { voltage: 5, current: 1, load: 10 });
        await setOutput(bb3, 2, { voltage: 7, current: 1, load: 10 });
        await bb3.write(`SIMU:REL ${relays}`);
        await settle();
        const ch1 = await measure(bb3, 1);
        const ch2 = await measure(bb3, 2);
        assertNear(ch1.u, 5, { abs: 0.01 });
        assertNear(ch1.i, 0.5, { abs: 0.01 });
        assertNear(ch2.u, 7, { abs: 0.01 });
        assertNear(ch2.i, 0.7, { abs: 0.01 });
    });
}

test("PAR3: slot 4 in parallel with slot 1", { slots: { 1: "dcp405plus", 4: "dcp405plus" }, simOnly: true }, async bb3 => {
    // the power channels are numbered by slot: slot 4 is CH2
    await setOutput(bb3, 1, { voltage: 10, current: 1.5, load: 5 });
    await setOutput(bb3, 2, { voltage: 10, current: 1.5 });
    await bb3.write("SIMU:REL PAR3");
    await settle();
    for (const channel of [1, 2]) {
        const m = await measure(bb3, channel);
        assertNear(m.u, 10, { abs: 0.02 });
        assertNear(m.i, 1, { abs: 0.05 });
    }
});

test("PAR does not connect slot 4", { slots: { 1: "dcp405plus", 4: "dcp405plus" }, simOnly: true }, async bb3 => {
    await setOutput(bb3, 1, { voltage: 10, current: 3, load: 5 });
    await setOutput(bb3, 2, { voltage: 10, current: 3, load: 10 });
    await bb3.write("SIMU:REL PAR");
    await settle();
    // slot 2 is empty: CH1 alone on its load, CH2 (slot 4) on its own
    assertNear((await measure(bb3, 1)).i, 2, { abs: 0.02 });
    assertNear((await measure(bb3, 2)).i, 1, { abs: 0.02 });
});

test("~DIB_FAULT: pulled by the test", options, async bb3 => {
    assert.equal(await bb3.queryInt("SIMU:DIBF?"), 0);
    await bb3.write("SIMU:DIBF ON");
    assert.equal(await bb3.queryInt("SIMU:DIBF?"), 1);
    await bb3.write("SIMU:DIBF OFF");
    assert.equal(await bb3.queryInt("SIMU:DIBF?"), 0);
});
