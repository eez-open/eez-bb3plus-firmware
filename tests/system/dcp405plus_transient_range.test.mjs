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

// The DCP405+ current range and the transient modes. The same DAC code is 100
// times more current in the 5 A range than in the 50 mA range:
// - the range can't be changed while a transient mode (step, list, function
//   generator) is initiated or runs (SCPI error 308, the page field write is
//   refused); a profile recall aborts the run first, so it sets the range
// - at a range switch the DAC already has its new code before the 5 A range
//   (no spike until the next DAC tick)

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";

const options = { slots: { 1: "dcp405plus" }, simOnly: true };

const SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER = 308;

// ch_current_range_selection
const RANGE_HIGH = 1;
const RANGE_LOW = 2;

async function current(bb3) {
    await sleep(300);
    return bb3.queryFloat("MEAS:CURR?");
}

// a module page sets the field: it reaches the module in the next frames
async function setFieldAsPage(bb3, field, value) {
    await bb3.write(`DEBU:MOD:FIEL 1,"${field}",${value}`);
    await sleep(200);
}

// the value BB3+ has, after the module sent the changes
async function field(bb3, name) {
    await sleep(200);
    return bb3.queryInt(`DEBU:MOD:FIEL? 1,"${name}"`);
}

// the range can't be changed, neither by SCPI nor by the page
async function assertRangeLocked(bb3, range, selection) {
    await bb3.expectError("SENS:CURR:RANG 5", SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
    await bb3.expectError("SENS:CURR:RANG 0.05", SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
    await bb3.expectError("SENS:CURR:RANG BEST", SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
    assertNear(await bb3.queryFloat("SENS:CURR:RANG?"), range, { abs: 1e-6 });

    await setFieldAsPage(bb3, "ch_current_range_selection", selection == RANGE_LOW ? RANGE_HIGH : RANGE_LOW);
    assert.equal(await field(bb3, "ch_current_range_selection"), selection);
}

// DC 25 mA into 1 ohm: CC, far from the 10 V
async function setupFunctionGenerator(bb3) {
    await bb3.write("INST CH1");
    await bb3.write("SIMU:LOAD 1");
    await bb3.write("VOLT:MODE FUNC");
    await bb3.write("CURR:MODE FUNC");
    await bb3.write("VOLT:FUNC:SHAP DC");
    await bb3.write("VOLT:FUNC:AMPL 10");
    await bb3.write("CURR:FUNC:SHAP DC");
    await bb3.write("CURR:FUNC:AMPL 0.025");
}

test("dcp405+ function generator: the current range can't be changed while it runs", options, async bb3 => {
    await setupFunctionGenerator(bb3);
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("TRIG:SOUR BUS");

    // initiated
    await bb3.write("INIT");
    await assertRangeLocked(bb3, 0.05, RANGE_LOW);

    await bb3.write("*TRG");
    assertNear(await current(bb3), 0.025, { abs: 0.001 });
    await assertRangeLocked(bb3, 0.05, RANGE_LOW);
    assertNear(await current(bb3), 0.025, { abs: 0.001 });

    await bb3.write("ABOR");
    await bb3.write("SENS:CURR:RANG 5");
    assertNear(await bb3.queryFloat("SENS:CURR:RANG?"), 5, { abs: 1e-6 });
    assert.deepEqual(await bb3.errors(), []);
});

test("dcp405+ list: the current range can't be changed while it runs", options, async bb3 => {
    await bb3.write("INST CH1");
    // BEST: the list's max current fixes the range for the run
    await bb3.write("LIST:VOLT 1,2");
    await bb3.write("LIST:CURR 0.01,0.02");
    await bb3.write("LIST:DWEL 1");
    await bb3.write("LIST:COUN 1");
    await bb3.write("VOLT:MODE LIST");
    await bb3.write("CURR:MODE LIST");
    await bb3.write("TRIG:SOUR BUS");
    await bb3.write("INIT");
    await bb3.write("*TRG");
    await sleep(500);
    await assertRangeLocked(bb3, 0.05, RANGE_LOW);

    // BEST again after the list
    await sleep(2500);
    assert.equal(await bb3.queryStr("SENS:CURR:RANG?"), "BEST");
    await bb3.write("SENS:CURR:RANG 5");
    assertNear(await bb3.queryFloat("SENS:CURR:RANG?"), 5, { abs: 1e-6 });
    assert.deepEqual(await bb3.errors(), []);
});

test("dcp405+ profile recall during the function generator sets the current range", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SENS:CURR:RANG 5");
    await bb3.write("*SAV 1");

    await setupFunctionGenerator(bb3);
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("TRIG:SOUR IMM");
    await bb3.write("INIT");
    assertNear(await current(bb3), 0.025, { abs: 0.001 });

    // the run is aborted before the module fields of the profile
    await bb3.write("*RCL 1");
    await sleep(500);
    assertNear(await bb3.queryFloat("SENS:CURR:RANG?"), 5, { abs: 1e-6 });
    assert.match(await bb3.query("CURR:MODE?"), /^FIX/);
    assert.match(await bb3.query("VOLT:MODE?"), /^FIX/);
    assert.deepEqual(await bb3.errors(), []);
});

test("dcp405+ STEP: the current range can't be changed while the ramp runs", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SIMU:LOAD 1");
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("VOLT 10");
    await bb3.write("CURR 0.01");
    await bb3.write("VOLT:TRIG 10");
    await bb3.write("CURR:TRIG 0.04");
    await bb3.write("VOLT:RAMP:DUR 0.002");
    await bb3.write("CURR:RAMP:DUR 4");
    await bb3.write("OUTP:DEL:DUR 0,(@101)");
    await bb3.write("VOLT:MODE STEP");
    await bb3.write("CURR:MODE STEP");
    await bb3.write("OUTP ON");
    await bb3.write("TRIG:SOUR IMM");
    await bb3.write("INIT");

    await sleep(500);
    await assertRangeLocked(bb3, 0.05, RANGE_LOW);

    // the run ends with the ramp
    await sleep(4000);
    assertNear(await current(bb3), 0.04, { abs: 0.001 });
    await bb3.write("SENS:CURR:RANG 5");
    assertNear(await bb3.queryFloat("SENS:CURR:RANG?"), 5, { abs: 1e-6 });
    assert.deepEqual(await bb3.errors(), []);
});

// the simulator's DIAG:INFO:ADC? line: the largest current the I DAC code
// asked for at a range switch since the last query
async function rangeSwitchMaxCurrent(bb3) {
    const response = await bb3.query("DIAG:INFO:ADC? (@101)");
    const match = /"RANGE_SWITCH_I_MAX=([^ "]+) A"/.exec(response);
    assert.ok(match, response);
    return Number(match[1]);
}

// the range switch doesn't ask for more than the current set (25 mA)
async function switchRange(bb3, range) {
    await rangeSwitchMaxCurrent(bb3);
    await bb3.write(`SENS:CURR:RANG ${range}`);
    const i = await rangeSwitchMaxCurrent(bb3);
    assert.ok(i <= 0.026, `${i} A at the switch to the ${range} A range`);
}

test("dcp405+ range switch: no current spike with a fixed set current", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SIMU:LOAD 1");
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("VOLT 10");
    await bb3.write("CURR 0.025");
    await bb3.write("OUTP ON");
    await sleep(300);

    await switchRange(bb3, 5);
    assertNear(await current(bb3), 0.025, { abs: 0.005 });
    await switchRange(bb3, 0.05);
    assertNear(await current(bb3), 0.025, { abs: 0.001 });
});
