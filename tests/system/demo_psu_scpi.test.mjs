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

// The Demo PSU (modules/module-demo-psu) follows
// the rules of the DCP405+: the function generator offset, the trigger modes,
// the OVP level range, OUTPut while the trigger is initiated, SIMUlator:LOAD.
// Its function generator drives only the voltage.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";

const slots = { 1: "demo-psu" };

test("demo psu VOLT:FUNC:OFFS is refused for DC", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:FUNC:SHAP DC");
    await bb3.expectError("VOLT:FUNC:OFFS 5", -200);
    await bb3.write("VOLT:FUNC:SHAP SIN");
    await bb3.write("VOLT:FUNC:AMPL 10");
    await bb3.write("VOLT:FUNC:OFFS 15");
    assertNear(await bb3.queryFloat("VOLT:FUNC:OFFS?"), 15);
});

test("demo psu trigger mode per resource, INIT needs the same modes", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:MODE STEP");
    assert.equal(await bb3.queryStr("VOLT:MODE?"), "STEP");
    assert.equal(await bb3.queryStr("CURR:MODE?"), "FIX");
    await bb3.write("TRIG:SOUR BUS");
    await bb3.expectError("INIT", 304);
    await bb3.write("CURR:MODE STEP");
    await bb3.write("INIT");
    assert.equal(await bb3.queryStr("CURR:MODE?"), "STEP");
    await bb3.expectError("CURR:MODE FIX", 308);
    await bb3.write("ABOR");
});

// The function generator page puts only U in FUNC, the resource the module
// lists (SYST:CHAN:FUNC?)
test("demo psu function generator drives only the voltage, the current stays fixed", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    assert.equal(await bb3.query("SYST:CHAN:FUNC? (@101)"), '"U","U"');
    await bb3.expectError("CURR:MODE FUNC", -224);
    assert.equal(await bb3.queryStr("CURR:MODE?"), "FIX");

    await bb3.write("VOLT 1");
    await bb3.write("VOLT:MODE FUNC");
    await bb3.write("VOLT:FUNC:SHAP DC");
    await bb3.write("VOLT:FUNC:AMPL 5");
    await bb3.write("OUTP ON");
    await bb3.write("TRIG:SOUR IMM");
    await bb3.write("INIT");
    let voltage;
    for (let i = 0; i < 20; i++) {
        await sleep(100);
        voltage = await bb3.queryFloat("MEAS:VOLT?");
        if (Math.abs(voltage - 5) < 0.1) {
            break;
        }
    }
    assertNear(voltage, 5, { abs: 0.1 });
    await bb3.write("ABOR");

    // a list or a ramp of the current doesn't go with it
    await bb3.write("CURR:MODE STEP");
    await bb3.expectError("INIT", 304);
});

test("demo psu OVP level from the set voltage to 40 V", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    assertNear(await bb3.queryFloat("VOLT:PROT?"), 40);
    assertNear(await bb3.queryFloat("VOLT:PROT? MAX"), 40);
    await bb3.write("VOLT 10");
    assertNear(await bb3.queryFloat("VOLT:PROT? MIN"), 10);
    await bb3.expectError("VOLT:PROT 5", -222);
    await bb3.expectError("VOLT:PROT 41", -222);
    await bb3.write("VOLT:PROT 20");
    assertNear(await bb3.queryFloat("VOLT:PROT?"), 20);
    // a higher set voltage raises the level
    await bb3.write("VOLT 25");
    assertNear(await bb3.queryFloat("VOLT:PROT?"), 25);
    await bb3.write("VOLT:PROT MIN");
    assertNear(await bb3.queryFloat("VOLT:PROT?"), 25);
});

test("demo psu OUTP ON while the trigger is initiated: 308", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:MODE STEP");
    await bb3.write("CURR:MODE STEP");
    await bb3.write("TRIG:SOUR BUS");
    await bb3.write("INIT");
    await bb3.expectError("OUTP ON", 308);
    assert.equal(await bb3.queryInt("OUTP?"), 0);
    // still initiated: the run starts at *TRG and turns the output on
    await bb3.write("*TRG");
    await sleep(500);
    assert.equal(await bb3.queryInt("OUTP?"), 1);
    // turning it off aborts the run
    await bb3.write("OUTP OFF");
    await sleep(200);
    assert.equal(await bb3.queryInt("OUTP?"), 0);
});

test("demo psu SIMUlator:LOAD MIN, MAX, DEF", { slots, simOnly: true }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("SIMU:LOAD MAX");
    assertNear(await bb3.queryFloat("SIMU:LOAD?"), 1000);
    await bb3.write("SIMU:LOAD MIN");
    assertNear(await bb3.queryFloat("SIMU:LOAD?"), 1);
    await bb3.write("SIMU:LOAD DEF");
    assertNear(await bb3.queryFloat("SIMU:LOAD?"), 10);
    await bb3.expectError("SIMU:LOAD 0.5", -222);
});

// The Chart widget draws the power from the same history as the voltage and the
// current: the product of each two readings
test("demo psu the YT history of the power", { slots, simOnly: true }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 10");
    await bb3.write("CURR 2");
    await bb3.write("OUTP ON");
    let values = [];
    for (let i = 0; i < 50 && !(values.at(-1) > 1); i++) {
        await sleep(100);
        values = (await bb3.query('DEBU:MOD:SAMP? 1,"p.mon",5')).split(",").slice(2).map(Number);
    }
    await sleep(500);
    const samples = async field =>
        (await bb3.query(`DEBU:MOD:SAMP? 1,"${field}",100`)).split(",").map(Number);
    const [period, position, ...power] = await samples("p.mon");
    const [uPeriod, uPosition, ...voltage] = await samples("u.mon");
    const [, , ...current] = await samples("i.mon");
    assert.equal(period, uPeriod);
    assert.ok(Math.abs(uPosition - position) * period < 0.5, `positions ${uPosition} and ${position}`);
    assert.ok(power.every(value => value > 1), `${power}`);
    assertNear(power.at(-1), voltage.at(-1) * current.at(-1), { rel: 0.05 });
});
