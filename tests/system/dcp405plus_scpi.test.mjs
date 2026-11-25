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

// SCPI commands of the DCP405+ (module-dcp405plus scpi.c): APPLy?, the
// triggered levels, the durations, OUTPut while the trigger is initiated and
// the calibration point data.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";

const slots = { 1: "dcp405plus", 2: "dcp405plus" };

test("dcp405+ APPLy? has no channel prefix", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 12");
    await bb3.write("CURR 1.5");
    assert.equal(await bb3.query("APPL? (@101)"), "40 V/5 A, 12, 1.5");
    assertNear(parseFloat(await bb3.query("APPL? (@101),VOLT")), 12);
    assertNear(parseFloat(await bb3.query("APPL? (@101),CURR")), 1.5);
});

test("dcp405+ APPLy? gives the ratings of the coupled channel", { slots, simOnly: true }, async bb3 => {
    await bb3.write("INST:COUP:TRAC SER");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 60");
    await bb3.write("CURR 1");
    assert.equal(await bb3.query("APPL? (@101)"), "80 V/5 A, 60, 1");
    await bb3.write("INST:COUP:TRAC PAR");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 10");
    await bb3.write("CURR 8");
    assert.equal(await bb3.query("APPL? (@101)"), "40 V/10 A, 10, 8");
});

test("dcp405+ VOLT:TRIG and CURR:TRIG UP and DOWN start from the triggered level", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 5");
    await bb3.write("VOLT:STEP 1");
    await bb3.write("VOLT:TRIG 10");
    await bb3.write("VOLT:TRIG UP");
    assertNear(await bb3.queryFloat("VOLT:TRIG?"), 11);
    await bb3.write("VOLT:TRIG DOWN");
    await bb3.write("VOLT:TRIG DOWN");
    assertNear(await bb3.queryFloat("VOLT:TRIG?"), 9);
    // the set voltage doesn't change
    assertNear(await bb3.queryFloat("VOLT?"), 5);

    await bb3.write("CURR 0.5");
    await bb3.write("CURR:STEP 0.1");
    await bb3.write("CURR:TRIG 2");
    await bb3.write("CURR:TRIG UP");
    assertNear(await bb3.queryFloat("CURR:TRIG?"), 2.1, { abs: 1e-6 });
    await bb3.write("CURR:TRIG DOWN");
    await bb3.write("CURR:TRIG DOWN");
    assertNear(await bb3.queryFloat("CURR:TRIG?"), 1.9, { abs: 1e-6 });
    assertNear(await bb3.queryFloat("CURR?"), 0.5);
});

test("dcp405+ durations are range checked", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");

    // the voltage ramp: 0.002 to 10 s
    await bb3.expectError("VOLT:RAMP:DUR 0.001", -222);
    await bb3.expectError("VOLT:RAMP:DUR 11", -222);
    await bb3.expectError("VOLT:RAMP:DUR -1", -222);
    await bb3.write("VOLT:RAMP:DUR 0.5");
    assertNear(await bb3.queryFloat("VOLT:RAMP:DUR?"), 0.5);
    assertNear(await bb3.queryFloat("VOLT:RAMP:DUR? MIN"), 0.002);

    // the current ramp: 0 (no ramp) to 10 s
    await bb3.expectError("CURR:RAMP:DUR 10.5", -222);
    await bb3.expectError("CURR:RAMP:DUR -0.1", -222);
    await bb3.write("CURR:RAMP:DUR 0");
    assertNear(await bb3.queryFloat("CURR:RAMP:DUR?"), 0);
    assertNear(await bb3.queryFloat("CURR:RAMP:DUR? MIN"), 0);
    await bb3.write("CURR:RAMP:DUR 2");
    assertNear(await bb3.queryFloat("CURR:RAMP:DUR?"), 2);

    // the output delay: 0 (no delay) to 10 s, *RST 0 s
    await bb3.write("*RST");
    await bb3.write("INST:SEL CH1");
    assertNear(await bb3.queryFloat("OUTP:DEL:DUR? (@101)"), 0);
    assertNear(await bb3.queryFloat("OUTP:DEL:DUR? (@101),MIN"), 0);
    assertNear(await bb3.queryFloat("OUTP:DEL:DUR? (@101),MAX"), 10);
    await bb3.expectError("OUTP:DEL:DUR 20,(@101)", -222);
    await bb3.expectError("OUTP:DEL:DUR -1,(@101)", -222);
    await bb3.write("OUTP:DEL:DUR 0.25,(@101)");
    assertNear(await bb3.queryFloat("OUTP:DEL:DUR? (@101)"), 0.25);
    await bb3.write("OUTP:DEL:DUR 0,(@101)");
    assertNear(await bb3.queryFloat("OUTP:DEL:DUR? (@101)"), 0);
});

test("dcp405+ step without ramp and delay", { slots, simOnly: true }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("SIMU:LOAD 100");
    await bb3.write("VOLT 2");
    await bb3.write("CURR 1");
    await bb3.write("VOLT:TRIG 8");
    await bb3.write("CURR:TRIG 1");
    await bb3.write("VOLT:RAMP:DUR 0.002");
    await bb3.write("CURR:RAMP:DUR 0");
    await bb3.write("OUTP:DEL:DUR 0,(@101)");
    await bb3.write("VOLT:MODE STEP");
    await bb3.write("CURR:MODE STEP");
    await bb3.write("OUTP ON");
    await bb3.write("TRIG:SOUR IMM");
    await bb3.write("INIT");
    await sleep(500);
    assertNear(await bb3.queryFloat("MEAS:VOLT?"), 8, { abs: 0.05 });
});

test("dcp405+ OUTP ON while the trigger is initiated: 308, the trigger stays initiated", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:TRIG 5");
    await bb3.write("CURR:TRIG 1");
    await bb3.write("VOLT:MODE STEP");
    await bb3.write("CURR:MODE STEP");
    await bb3.write("TRIG:SOUR BUS");
    await bb3.write("INIT");
    assert.equal(await bb3.queryInt("OUTP? (@101)"), 0);
    await bb3.expectError("OUTP ON,(@101)", 308);
    assert.equal(await bb3.queryInt("OUTP? (@101)"), 0);
    // still initiated: the run starts at *TRG and turns the output on
    // (OUTPut:TRIGgered ON)
    await bb3.write("*TRG");
    await sleep(500);
    assert.equal(await bb3.queryInt("OUTP? (@101)"), 1);
    assertNear(await bb3.queryFloat("VOLT?"), 5);
});

test("dcp405+ OUTP OFF while the trigger is initiated aborts the trigger", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 1");
    await bb3.write("OUTP ON");
    await bb3.write("VOLT:TRIG 5");
    await bb3.write("CURR:TRIG 1");
    await bb3.write("VOLT:MODE STEP");
    await bb3.write("CURR:MODE STEP");
    await bb3.write("TRIG:SOUR BUS");
    await bb3.write("INIT");
    await bb3.write("OUTP OFF");
    assert.equal(await bb3.queryInt("OUTP? (@101)"), 0);
    // aborted: *TRG doesn't start a run
    await bb3.write("*TRG");
    await sleep(500);
    assert.equal(await bb3.queryInt("OUTP? (@101)"), 0);
    assertNear(await bb3.queryFloat("VOLT?"), 1);
});

test("dcp405+ OUTP in the fixed mode while the trigger is initiated", { slots }, async bb3 => {
    // CH2 takes part in the run, CH1 doesn't
    await bb3.write("INST:SEL CH2");
    await bb3.write("VOLT:MODE STEP");
    await bb3.write("CURR:MODE STEP");
    await bb3.write("TRIG:SOUR BUS");
    await bb3.write("INIT");
    await bb3.write("OUTP ON,(@101)");
    assert.equal(await bb3.queryInt("OUTP? (@101)"), 1);
    await bb3.write("ABOR");
});

test("dcp405+ CALibration:POINt:DATA needs the value", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.expectError("CAL:POIN:DATA", -109);
});

test("dcp405+ calibration while the trigger is initiated: 308", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:MODE STEP");
    await bb3.write("CURR:MODE STEP");
    await bb3.write("TRIG:SOUR BUS");
    await bb3.write("INIT");
    await bb3.expectError('CAL ON,"eezbb3"', 308);
    await bb3.expectError('CAL OFF,"eezbb3"', 308);
    await bb3.write("ABOR");
});

// the lines of a DIAGnostic query: the quoted strings of the answer
async function diagLines(bb3, command) {
    return [...(await bb3.query(command)).matchAll(/"([^"]*)"/g)].map(match => match[1]);
}

test("dcp405+ DIAG:INFO:ADC?, CPU? and REGS? each give their own lines", { slots }, async bb3 => {
    const adc = await diagLines(bb3, "DIAG:INFO:ADC? (@101)");
    assert.deepEqual(adc.slice(0, 4).map(line => line.split("=")[0]), ["U_SET", "U_MON", "I_SET", "I_MON"]);
    assert.match(adc[4], /^ADC_RATE=\d+ SPS$/);
    assert.ok(adc.every(line => !/^(CPU|LOOPS|TMP126|IOEXP)/.test(line)), adc.join("|"));

    // not measured in the simulator
    const cpu = await diagLines(bb3, "DIAG:INFO:CPU? (@101)");
    assert.ok(cpu.join("|") === "CPU=NOT_MEASURED" || /^CPU_ADC_ISR=/.test(cpu[0]), cpu.join("|"));

    const regs = await diagLines(bb3, "DIAG:INFO:REGS? (@201)");
    assert.equal(regs.length, 2);
    assert.match(regs[0], /^TMP126=(SIMULATED|OK|NOT_FOUND)/);
    assert.match(regs[1], /^IOEXP=(SIMULATED|OK CONF=00003F|NOT_FOUND)/);

    // the INFOrmation node is optional
    assert.deepEqual(await diagLines(bb3, "DIAG:REGS? (@201)"), regs);
});
