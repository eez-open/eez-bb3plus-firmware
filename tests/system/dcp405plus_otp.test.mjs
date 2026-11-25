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

// The over-temperature protection of the DCP405+ (module-dcp405plus
// channel.c): the BB3+ commands SYSTem:MEASure:TEMPerature? and
// SYSTem:TEMPerature:PROTection... with a channel list as the sensor go to the
// module of the channel. The simulated temperature is set with
// SIMUlator:TEMPerature.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";

const slots = { 1: "dcp405plus", 2: "dcp405plus" };

// bit 4 of the QUEStionable register of the channel
const QUES_TEMP = 1 << 4;

// BB3+ polls the status of the module: the QUEStionable bits of CH1 follow
// within a while
async function quesTemp(bb3, expected) {
    let value;
    for (let i = 0; i < 30; i++) {
        value = (await bb3.queryInt("STAT:QUES:INST:ISUM1:COND?")) & QUES_TEMP;
        if (value === expected) {
            break;
        }
        await sleep(100);
    }
    assert.equal(value, expected);
}

test("dcp405+ temperature of the channel", { slots, simOnly: true }, async bb3 => {
    assertNear(await bb3.queryFloat("SYST:MEAS:TEMP? (@101)"), 25);
    await bb3.write("SIMU:TEMP 40,(@201)");
    assertNear(await bb3.queryFloat("SIMU:TEMP? (@201)"), 40);
    await sleep(200);
    assertNear(await bb3.queryFloat("SYST:MEAS:TEMP? (@201)"), 40);
    assertNear(await bb3.queryFloat("SYST:MEAS:TEMP? CH2"), 40);
    assertNear(await bb3.queryFloat("SYST:MEAS:TEMP? (@101)"), 25);
    await bb3.expectError("SIMU:TEMP 300,(@201)", -222);
});

test("dcp405+ OTP settings, *RST defaults", { slots }, async bb3 => {
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:STAT? (@101)"), 1);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? (@101)"), 60);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT:DEL? (@101)"), 30);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@101)"), 0);

    await bb3.write("SYST:TEMP:PROT 70,(@101)");
    await bb3.write("SYST:TEMP:PROT:DEL 5,(@101)");
    await bb3.write("SYST:TEMP:PROT:STAT OFF,(@101)");
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? (@101)"), 70);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT:DEL? (@101)"), 5);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:STAT? (@101)"), 0);
    // the other module keeps its own
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? (@201)"), 60);

    await bb3.expectError("SYST:TEMP:PROT 101,(@101)", -222);
    await bb3.expectError("SYST:TEMP:PROT:DEL 301,(@101)", -222);
    await bb3.write("SYST:TEMP:PROT MAX,(@101)");
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? (@101)"), 100);
    await bb3.write("SYST:TEMP:PROT:DEL DEF,(@101)");
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT:DEL? (@101)"), 30);

    await bb3.write("*RST");
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? (@101)"), 60);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:STAT? (@101)"), 1);
});

test("dcp405+ OTP trips: output off, QUES TEMP, cleared", { slots, simOnly: true }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("SIMU:LOAD 100");
    await bb3.write("VOLT 5");
    await bb3.write("OUTP ON");
    await bb3.write("SYST:TEMP:PROT 50,(@101)");
    await bb3.write("SYST:TEMP:PROT:DEL 0.5,(@101)");

    // below the level: nothing
    await bb3.write("SIMU:TEMP 45,(@101)");
    await sleep(800);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@101)"), 0);
    assert.equal(await bb3.queryInt("OUTP? (@101)"), 1);

    // at the level, after the delay
    await bb3.write("SIMU:TEMP 55,(@101)");
    await sleep(200);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@101)"), 0);
    await sleep(800);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@101)"), 1);
    assert.equal(await bb3.queryInt("OUTP? (@101)"), 0);
    await quesTemp(bb3, QUES_TEMP);
    // the other channel isn't affected
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@201)"), 0);

    // the output can't be turned on while it is tripped
    await bb3.expectError("OUTP ON", 201);

    // clearing while still hot: it trips again after the delay
    await bb3.write("SYST:TEMP:PROT:CLE (@101)");
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@101)"), 0);
    await sleep(1000);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@101)"), 1);

    // cooled down: OUTPut:PROTection:CLEar clears it too
    await bb3.write("SIMU:TEMP 25,(@101)");
    await bb3.write("OUTP:PROT:CLE (@101)");
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@101)"), 0);
    await quesTemp(bb3, 0);
    await bb3.write("OUTP ON");
    assert.equal(await bb3.queryInt("OUTP? (@101)"), 1);
});

test("dcp405+ OTP off: no trip", { slots, simOnly: true }, async bb3 => {
    await bb3.write("SYST:TEMP:PROT:STAT OFF,(@101)");
    await bb3.write("SYST:TEMP:PROT:DEL 0,(@101)");
    await bb3.write("SIMU:TEMP 90,(@101)");
    await sleep(500);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@101)"), 0);
    await bb3.write("SYST:TEMP:PROT:STAT ON,(@101)");
    await sleep(500);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@101)"), 1);
});

test("dcp405+ OTP settings in the profile", { slots, simOnly: true }, async bb3 => {
    await bb3.write("SYST:TEMP:PROT 75,(@101)");
    await bb3.write("SYST:TEMP:PROT:DEL 12,(@101)");
    await bb3.write("SYST:TEMP:PROT:STAT OFF,(@101)");
    await sleep(300);
    await bb3.write("*SAV 1");
    await bb3.write("*RST");
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? (@101)"), 60);
    await bb3.write("*RCL 1");
    await sleep(500);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? (@101)"), 75);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT:DEL? (@101)"), 12);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:STAT? (@101)"), 0);
});

test("dcp405+ OTP of a coupled pair", { slots, simOnly: true }, async bb3 => {
    await bb3.write("INST:COUP:TRAC SER");
    await bb3.write("INST:SEL CH1");
    await bb3.write("SYST:TEMP:PROT 50,(@101)");
    await bb3.write("SYST:TEMP:PROT:DEL 0,(@101)");
    await sleep(300);
    // the follower takes the leader's settings
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? (@201)"), 50);
    // and refuses its own
    await bb3.expectError("SYST:TEMP:PROT 70,(@201)", 312);

    await bb3.write("SIMU:LOAD 100");
    await bb3.write("VOLT 10");
    await bb3.write("OUTP ON");
    await sleep(300);
    // the follower trips: the coupled channel trips
    await bb3.write("SIMU:TEMP 60,(@201)");
    await sleep(500);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@101)"), 1);
    assert.equal(await bb3.query("OUTP? (@101,201)"), "0,0");

    await bb3.write("SIMU:TEMP 25,(@201)");
    await bb3.write("SYST:TEMP:PROT:CLE (@101)");
    await sleep(500);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@101)"), 0);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@201)"), 0);
});
