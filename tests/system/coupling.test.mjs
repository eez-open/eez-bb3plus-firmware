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

// Coupling (INSTrument:COUPle:TRACking, src/bb3/coupling/coupling.h): common
// ground and split rails of the modules in slots 1 and 2 (and slot 4 for
// common ground), with the relays of the simulated board.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";

const options = { slots: { 1: "dcp405plus", 2: "dcp405plus" }, simOnly: true };

const OPER_GROUP_COMMON_GND = 1 << 6;
const OPER_GROUP_SPLIT_RAILS = 1 << 7;

async function operCondition(bb3) {
    return bb3.queryInt("STAT:OPER:COND?");
}

test("coupling: none at the start", options, async bb3 => {
    assert.equal(await bb3.queryStr("INST:COUP:TRAC?"), "NONE");
    assert.equal(await bb3.query("SIMU:REL?"), "NONE");
});

test("coupling: common ground", options, async bb3 => {
    await bb3.write("OUTP ON,(@101,201)");
    await bb3.write("INST:COUP:TRAC CGND");
    assert.equal(await bb3.queryStr("INST:COUP:TRAC?"), "CGND");
    assert.equal(await bb3.query("SIMU:REL?"), "CGND");
    assert.equal((await operCondition(bb3)) & OPER_GROUP_COMMON_GND, OPER_GROUP_COMMON_GND);
    // the modules switched their outputs off before the relays
    assert.equal(await bb3.query("OUTP? (@101,201)"), "0,0");
    // the channels stay independent
    await bb3.write("OUTP ON,(@101)");
    assert.equal(await bb3.query("OUTP? (@101,201)"), "1,0");
});

test("coupling: the calibration of a coupled module is refused", options, async bb3 => {
    for (const type of ["CGND", "SRA"]) {
        await bb3.write(`INST:COUP:TRAC ${type}`);
        for (const channel of ["CH1", "CH2"]) {
            await bb3.write(`INST:SEL ${channel}`);
            await bb3.expectError("CAL:STAT OFF", 312);
            // the queries answer
            assert.equal(await bb3.query("CAL:STAT?"), "0");
        }
    }
    // uncoupled, the module decides (the simulated one has no calibration
    // data: 110)
    await bb3.write("INST:COUP:TRAC NONE");
    await bb3.write("INST:SEL CH1");
    await bb3.expectError("CAL:STAT OFF", 110);
});

test("coupling: split rails, from common ground", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC CGND");
    await bb3.write("INST:COUP:TRAC SRA");
    assert.equal(await bb3.queryStr("INST:COUP:TRAC?"), "SRAIL");
    assert.equal(await bb3.query("SIMU:REL?"), "SRA");
    const oper = await operCondition(bb3);
    assert.equal(oper & (OPER_GROUP_COMMON_GND | OPER_GROUP_SPLIT_RAILS), OPER_GROUP_SPLIT_RAILS);
});

test("coupling: none releases the relays", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SRAIL");
    await bb3.write("INST:COUP:TRAC NONE");
    assert.equal(await bb3.queryStr("INST:COUP:TRAC?"), "NONE");
    assert.equal(await bb3.query("SIMU:REL?"), "NONE");
    assert.equal((await operCondition(bb3)) & (OPER_GROUP_COMMON_GND | OPER_GROUP_SPLIT_RAILS), 0);
});

test("coupling: parallel with slot 4 needs a power module there", options, async bb3 => {
    await bb3.expectError("INST:COUP:TRAC PAR1_3", -241);
    assert.equal(await bb3.queryStr("INST:COUP:TRAC?"), "NONE");
    assert.equal(await bb3.query("SIMU:REL?"), "NONE");
});

test("coupling: split rails with tracking", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SRA");
    await bb3.write("OUTP:TRAC (@101,201)");
    assert.equal(await bb3.query("OUTP:TRAC? (@101,201)"), "1,1");
    assert.equal(await bb3.queryStr("INST:COUP:TRAC?"), "SRAIL");
});

test("coupling: *RST uncouples", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC CGND");
    await bb3.write("*RST");
    // in the background
    for (let i = 0; i < 50 && (await bb3.query("SIMU:REL?")) !== "NONE"; i++) {
        await sleep(20);
    }
    assert.equal(await bb3.queryStr("INST:COUP:TRAC?"), "NONE");
    assert.equal(await bb3.query("SIMU:REL?"), "NONE");
});

test("coupling: saved in the profile", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC CGND");
    await bb3.write("*SAV 1");
    await bb3.write("INST:COUP:TRAC NONE");
    await bb3.write("*RCL 1");
    // switched in the background
    for (let i = 0; i < 50 && (await bb3.queryStr("INST:COUP:TRAC?")) !== "CGND"; i++) {
        await sleep(20);
    }
    assert.equal(await bb3.queryStr("INST:COUP:TRAC?"), "CGND");
    assert.equal(await bb3.query("SIMU:REL?"), "CGND");
});

test(
    "coupling: a module without a power channel in slot 2",
    { slots: { 1: "dcp405plus", 2: "mio168plus" }, simOnly: true },
    async bb3 => {
        await bb3.expectError("INST:COUP:TRAC CGND", -241);
        await bb3.expectError("INST:COUP:TRAC SRA", -241);
    }
);

test(
    "coupling: common ground also connects the power module in slot 4",
    { slots: { 1: "dcp405plus", 2: "dcp405plus", 4: "demo-psu" }, simOnly: true },
    async bb3 => {
        await bb3.write("OUTP ON,(@401)");
        await bb3.write("INST:COUP:TRAC CGND");
        assert.equal(await bb3.query("SIMU:REL?"), "CGND");
        // the module in slot 4 got the role too: its output went off
        assert.equal(await bb3.query("OUTP? (@401)"), "0");
    }
);
