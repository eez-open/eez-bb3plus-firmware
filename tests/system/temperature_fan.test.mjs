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

// The temperature sensors of BB3+ (SYSMCU, CM5) with their over-temperature
// protection, and the fan (fan.cpp). In the simulator the temperatures are
// set with SIMUlator:TEMPerature (25 °C at start) and the simulated fan turns
// with 30 RPM per % from 10 %, below 10 % it stalls (platform.cpp).

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";

const dcp = { 1: "dcp405plus" };
const mio = { 1: "mio168plus" };

// bits of the QUEStionable status register of BB3+
const QUES_TEMP = 1 << 4;
const QUES_FAN = 1 << 12;

// polls the query until check(value) is true (BB3+ reads the temperatures and
// sets the fan level every second)
async function waitFor(bb3, query, check, timeoutMs = 5000) {
    const start = Date.now();
    let value;
    for (;;) {
        value = await bb3.queryFloat(query);
        if (check(value)) {
            return value;
        }
        if (Date.now() - start > timeoutMs) {
            assert.fail(`${query}: ${value} after ${timeoutMs} ms`);
        }
        await sleep(200);
    }
}

test("the SYSMCU and CM5 temperatures", { slots: mio, simOnly: true }, async bb3 => {
    assertNear(await bb3.queryFloat("SYST:MEAS:TEMP? SYSMCU"), 25);
    assertNear(await bb3.queryFloat("SYST:MEAS:TEMP? CM5"), 25);
    // the MIO168+ has no temperature sensor: SYSMCU
    assertNear(await bb3.queryFloat("SYST:MEAS:TEMP?"), 25);

    await bb3.write("SIMU:TEMP 41.5,CM5");
    assertNear(await bb3.queryFloat("SIMU:TEMP? CM5"), 41.5);
    assertNear(await bb3.queryFloat("SYST:MEAS:TEMP? CM5"), 41.5);
    assertNear(await bb3.queryFloat("SYST:MEAS:TEMP? SYSMCU"), 25);

    // out of the valid range: the sensor fails (error 721 once, -240 for the
    // query), and is OK again with a valid reading
    await bb3.write("SIMU:TEMP 150,CM5");
    await assert.rejects(bb3.query("SYST:MEAS:TEMP? CM5"), err => err.code === -240);
    // 721 comes from the background thread, as a line of its own
    await sleep(500);
    await assert.rejects(bb3.write("*CLS"), err => err.code === 721);
    await bb3.expectError("SYST:MEAS:TEMP? CM5", -240);
    await bb3.write("SIMU:TEMP 30,CM5");
    assertNear(await bb3.queryFloat("SYST:MEAS:TEMP? CM5"), 30);

    assert.equal(await bb3.queryInt("DIAG:TEST? SYSMCUT"), 2);
    assert.equal(await bb3.queryInt("DIAG:TEST? CM5T"), 2);

    await bb3.expectError("SYST:MEAS:TEMP? AUX", -224);
});

test("the OTP settings of SYSMCU and CM5", { slots: mio }, async bb3 => {
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:STAT? SYSMCU"), 1);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:STAT? CM5"), 1);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? SYSMCU"), 70);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? CM5"), 90);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT:DEL? SYSMCU"), 30);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT:DEL? CM5"), 30);

    await bb3.write("SYST:TEMP:PROT 60,SYSMCU");
    await bb3.write("SYST:TEMP:PROT:DEL 5,CM5");
    await bb3.write("SYST:TEMP:PROT:STAT OFF,CM5");
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? SYSMCU"), 60);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? CM5"), 90);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT:DEL? CM5"), 5);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:STAT? CM5"), 0);

    // DEF depends on the sensor
    await bb3.write("SYST:TEMP:PROT DEF,SYSMCU");
    await bb3.write("SYST:TEMP:PROT 50,CM5");
    await bb3.write("SYST:TEMP:PROT DEF,CM5");
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? SYSMCU"), 70);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? CM5"), 90);
    await bb3.expectError("SYST:TEMP:PROT 101,SYSMCU", -222);

    await bb3.write("SYST:TEMP:PROT 60,SYSMCU");
    await bb3.write("*RST");
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? SYSMCU"), 70);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:STAT? CM5"), 1);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT:DEL? CM5"), 30);
});

test("the OTP settings of SYSMCU and CM5 in the profile", { slots: mio, simOnly: true }, async bb3 => {
    await bb3.write("SYST:TEMP:PROT 65,SYSMCU");
    await bb3.write("SYST:TEMP:PROT:DEL 12,SYSMCU");
    await bb3.write("SYST:TEMP:PROT:STAT OFF,CM5");
    await bb3.write("*SAV 1");
    await bb3.write("*RST");
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? SYSMCU"), 70);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:STAT? CM5"), 1);
    await bb3.write("*RCL 1");
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? SYSMCU"), 65);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT:DEL? SYSMCU"), 12);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:STAT? SYSMCU"), 1);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:STAT? CM5"), 0);
    assertNear(await bb3.queryFloat("SYST:TEMP:PROT? CM5"), 90);
});

test("the CM5 OTP trips: outputs off, QUES TEMP, power on refused, cleared", { slots: dcp, simOnly: true }, async bb3 => {
    await bb3.write("SYST:TEMP:PROT:DEL 0,CM5");
    await bb3.write("SYST:TEMP:PROT 50,CM5");
    await bb3.write("OUTP ON");
    assert.equal(await bb3.queryInt("OUTP?"), 1);

    await bb3.write("SIMU:TEMP 55,CM5");
    await waitFor(bb3, "SYST:TEMP:PROT:TRIP? CM5", v => v === 1);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? SYSMCU"), 0);
    assert.equal((await bb3.queryInt("STAT:QUES:COND?")) & QUES_TEMP, QUES_TEMP);
    await waitFor(bb3, "OUTP?", v => v === 0);
    await bb3.expectError("SYST:POW ON", 201);

    await bb3.write("SIMU:TEMP 25,CM5");
    await bb3.write("SYST:TEMP:PROT:CLE CM5");
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:TRIP? CM5"), 0);
    assert.equal((await bb3.queryInt("STAT:QUES:COND?")) & QUES_TEMP, 0);
    await bb3.write("SYST:POW ON");
    assert.deepEqual(await bb3.errors(), []);
});

test("the fan: test at boot, Auto mode from the temperatures", { slots: mio, simOnly: true }, async bb3 => {
    // the test at boot: 6 s at 30 %
    await waitFor(bb3, "SYST:FAN:STAT?", v => v === 1, 10000);
    assert.equal(await bb3.queryInt("DIAG:TEST? FAN"), 2);
    assert.equal(await bb3.query("SYST:FAN:MODE?"), "AUTO");

    // everything at 25 °C: the fan doesn't run
    await waitFor(bb3, "SYST:FAN:LEV:ACT?", v => v === 0);
    assert.equal(await bb3.queryInt("SYST:FAN:SPE?"), 0);

    // SYSMCU 60 °C: 50 .. 70 °C is 20 .. 100 %, the fan starts at once
    await bb3.write("SIMU:TEMP 60,SYSMCU");
    await waitFor(bb3, "SYST:FAN:LEV:ACT?", v => v === 60);
    await waitFor(bb3, "SYST:FAN:SPE?", v => v === 1800);

    // CM5 80 °C (65 .. 80 °C): the highest level wins
    await bb3.write("SIMU:TEMP 80,CM5");
    await waitFor(bb3, "SYST:FAN:LEV:ACT?", v => v > 60);
    await waitFor(bb3, "SYST:FAN:LEV:ACT?", v => v === 100, 8000);

    // cool again: the level goes down slowly (2 % per second)
    await bb3.write("SIMU:TEMP 25,CM5");
    await bb3.write("SIMU:TEMP 25,SYSMCU");
    await sleep(3000);
    const level = await bb3.queryInt("SYST:FAN:LEV:ACT?");
    assert.ok(level < 100 && level >= 90, `level ${level}`);
});

test("the fan: Manual mode, a stalled fan fails and recovers", { slots: mio, simOnly: true }, async bb3 => {
    await waitFor(bb3, "SYST:FAN:STAT?", v => v === 1, 10000);

    assert.equal(await bb3.queryInt("SYST:FAN:LEV?"), 50);
    await bb3.write("SYST:FAN:LEV 80");
    await bb3.write("SYST:FAN:MODE MAN");
    assert.equal(await bb3.query("SYST:FAN:MODE?"), "MAN");
    assert.equal(await bb3.queryInt("SYST:FAN:LEV?"), 80);
    await waitFor(bb3, "SYST:FAN:LEV:ACT?", v => v === 80);
    await waitFor(bb3, "SYST:FAN:SPE?", v => v === 2400);

    await bb3.expectError("SYST:FAN:LEV 101", -222);
    await bb3.expectError("SYST:FAN:MODE FAST", -224);
    await bb3.write("SYST:FAN:LEV DEF");
    assert.equal(await bb3.queryInt("SYST:FAN:LEV?"), 50);

    // the simulated fan stalls below 10 %
    await bb3.write("*CLS");
    await bb3.write("SYST:FAN:LEV 5");
    // the error is sent to the client when it happens (a line "**ERROR: ..."),
    // so no command meanwhile: about 1 s to the next level, 3 s stalled
    await sleep(7000);
    await assert.rejects(bb3.write("*CLS"), err => err.code === 630);
    assert.equal(await bb3.queryInt("SYST:FAN:STAT?"), 0);
    assert.equal((await bb3.queryInt("STAT:QUES:COND?")) & QUES_FAN, QUES_FAN);

    await bb3.write("SYST:FAN:LEV 50");
    await waitFor(bb3, "SYST:FAN:STAT?", v => v === 1, 8000);
    assert.equal((await bb3.queryInt("STAT:QUES:COND?")) & QUES_FAN, 0);

    // the Auto mode again (the settings are kept in /config.txt, not reset by *RST)
    await bb3.write("*RST");
    assert.equal(await bb3.query("SYST:FAN:MODE?"), "MAN");
    await bb3.write("SYST:FAN:MODE AUTO");
    await waitFor(bb3, "SYST:FAN:LEV:ACT?", v => v === 0);
});

test("the fan: 100 % while the 5 A range is calibrated, in both modes", { slots: dcp, simOnly: true }, async bb3 => {
    const level = expected => waitFor(bb3, "SYST:FAN:LEV:ACT?", v => v === expected);
    const VOLTAGE = 0;
    const CURRENT_5A = 1;
    const CURRENT_50MA = 2;
    const NONE = -1;

    await waitFor(bb3, "SYST:FAN:STAT?", v => v === 1, 10000);
    await level(0);

    // Auto: only while the value is selected
    await bb3.write('CAL ON,"eezbb3"');
    await bb3.write(`CAL:VAL ${CURRENT_5A}`);
    await level(100);
    assert.equal(await bb3.query("SYST:FAN:MODE?"), "AUTO");
    await bb3.write(`CAL:VAL ${NONE}`);
    await level(0);

    // the other values don't need it: the level stays for longer than the polls take
    for (const value of [VOLTAGE, CURRENT_50MA]) {
        await bb3.write(`CAL:VAL ${value}`);
        await sleep(4000);
        assert.equal(await bb3.queryInt("SYST:FAN:LEV:ACT?"), 0, `value ${value}`);
    }

    // Manual: the mode and its level stay
    await bb3.write("SYST:FAN:LEV 40");
    await bb3.write("SYST:FAN:MODE MAN");
    await level(40);
    await bb3.write(`CAL:VAL ${CURRENT_5A}`);
    await level(100);
    assert.equal(await bb3.query("SYST:FAN:MODE?"), "MAN");
    assert.equal(await bb3.queryInt("SYST:FAN:LEV?"), 40);

    // the output is turned off: nothing is calibrated
    await bb3.write("OUTP OFF");
    await level(40);

    // the calibration is ended while the value is selected
    await bb3.write(`CAL:VAL ${CURRENT_5A}`);
    await level(100);
    await bb3.write('CAL OFF,"eezbb3"');
    await level(40);
});
