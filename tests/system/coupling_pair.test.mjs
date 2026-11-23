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

// The leader and follower of a coupling (src/bb3/coupling/coupling.h): the
// roles, the coupling fields BB3+ copies between the two modules and the sync
// that goes to both. Two demo PSUs in parallel (the demo is the example of
// the coupling fields: the leader sends the follower its share, the follower
// applies it at the pulse and sends back its current).

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";

const options = { slots: { 1: "demo-psu", 2: "demo-psu" }, simOnly: true };

const OPER_GROUP_PARALLEL = 1 << 8;

async function channelValue(bb3, channel, query) {
    await bb3.write(`INST:SEL CH${channel}`);
    return bb3.queryFloat(query);
}

// the follower gets the value in the next frames and applies it at the pulse
async function waitFor(bb3, channel, query, expected) {
    let value;
    for (let i = 0; i < 50; i++) {
        value = await channelValue(bb3, channel, query);
        if (Math.abs(value - expected) < 1e-3) {
            return value;
        }
        await sleep(20);
    }
    return value;
}

test("pair: parallel couples the leader and the follower", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");
    assert.equal(await bb3.queryStr("INST:COUP:TRAC?"), "PAR1_2");
    assert.equal(await bb3.query("SIMU:REL?"), "PAR");
    assert.equal((await bb3.queryInt("STAT:OPER:COND?")) & OPER_GROUP_PARALLEL, OPER_GROUP_PARALLEL);
});

test("pair: the leader drives the follower through the coupling fields", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");

    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 12");
    await bb3.write("CURR 2");
    assertNear(await waitFor(bb3, 2, "VOLT?", 12), 12, { abs: 1e-3 });
    // parallel: the follower carries half of the current
    assertNear(await waitFor(bb3, 2, "CURR?", 1), 1, { abs: 1e-3 });
});

test("pair: the output switches in both at one sync", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");
    await bb3.write("OUTP ON,(@101)");
    assert.equal(await bb3.query("OUTP? (@101,201)"), "1,1");
    await bb3.write("OUTP OFF,(@101)");
    assert.equal(await bb3.query("OUTP? (@101,201)"), "0,0");
});

test("pair: the leader measures the current of both", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");
    await bb3.write("INST:SEL CH1");
    // 10 ohm loads: each module in CC at its 1 A share
    await bb3.write("VOLT 12");
    await bb3.write("CURR 2");
    await bb3.write("OUTP ON");
    await sleep(300);
    assertNear(await channelValue(bb3, 2, "MEAS:CURR?"), 1, { abs: 0.02 });
    assertNear(await channelValue(bb3, 1, "MEAS:CURR?"), 2, { abs: 0.04 });
});

test("pair: the follower refuses the commands that change it", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");
    await bb3.write("INST:SEL CH2");
    await bb3.expectError("VOLT 5", 312);
    await bb3.expectError("OUTP ON,(@201)", 312);
    // queries answer
    await bb3.queryFloat("VOLT?");
});

test("pair: the channels of a pair can't be tracked", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");
    await bb3.expectError("OUTP:TRAC (@101,201)", 312);
    await bb3.write("INST:COUP:TRAC NONE");
    await bb3.write("OUTP:TRAC (@101,201)");
    // and tracked channels can't be coupled in parallel
    await bb3.expectError("INST:COUP:TRAC PAR", 312);
});

test("pair: uncoupled, the follower is on its own again", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");
    await bb3.write("INST:COUP:TRAC NONE");
    assert.equal(await bb3.query("SIMU:REL?"), "NONE");
    await bb3.write("INST:SEL CH2");
    await bb3.write("VOLT 5");
    assertNear(await bb3.queryFloat("VOLT?"), 5, { abs: 1e-3 });
});

test(
    "pair: modules of different types are refused",
    { slots: { 1: "demo-psu", 2: "dcp405plus" }, simOnly: true },
    async bb3 => {
        await bb3.expectError("INST:COUP:TRAC PAR", -240);
        assert.equal(await bb3.query("SIMU:REL?"), "NONE");
    }
);
