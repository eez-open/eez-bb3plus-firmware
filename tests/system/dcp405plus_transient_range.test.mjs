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

// The DCP405+ current range changed while the function generator or a STEP
// ramp drives the I DAC: the current stays the same in amperes. The same DAC
// code is 100 times more current in the 5 A range than in the 50 mA range.
// At the switch itself the DAC already has its new code before the 5 A range
// (no spike until the next DAC tick).

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";

const options = { slots: { 1: "dcp405plus" }, simOnly: true };

async function current(bb3) {
    await sleep(300);
    return bb3.queryFloat("MEAS:CURR?");
}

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

test("dcp405+ range switch: no current spike while the function generator runs", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SIMU:LOAD 1");
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("VOLT:MODE FUNC");
    await bb3.write("CURR:MODE FUNC");
    await bb3.write("VOLT:FUNC:SHAP DC");
    await bb3.write("VOLT:FUNC:AMPL 10");
    await bb3.write("CURR:FUNC:SHAP DC");
    await bb3.write("CURR:FUNC:AMPL 0.025");
    await bb3.write("TRIG:SOUR IMM");
    await bb3.write("INIT");
    await sleep(300);

    await switchRange(bb3, 5);
    await switchRange(bb3, 0.05);
});

test("dcp405+ function generator: the current stays after a range change", options, async bb3 => {
    await bb3.write("INST CH1");
    // 25 mA into 1 ohm: CC, far from the 10 V
    await bb3.write("SIMU:LOAD 1");
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("VOLT:MODE FUNC");
    await bb3.write("CURR:MODE FUNC");
    await bb3.write("VOLT:FUNC:SHAP DC");
    await bb3.write("VOLT:FUNC:AMPL 10");
    await bb3.write("CURR:FUNC:SHAP DC");
    await bb3.write("CURR:FUNC:AMPL 0.025");
    await bb3.write("TRIG:SOUR IMM");
    await bb3.write("INIT");
    assertNear(await current(bb3), 0.025, { abs: 0.001 });

    await bb3.write("SENS:CURR:RANG 5");
    assertNear(await current(bb3), 0.025, { abs: 0.005 });

    await bb3.write("SENS:CURR:RANG 0.05");
    assertNear(await current(bb3), 0.025, { abs: 0.001 });

    // the amplitude changed in the 5 A range
    await bb3.write("SENS:CURR:RANG 5");
    await bb3.write("CURR:FUNC:AMPL 1");
    assertNear(await current(bb3), 1, { abs: 0.005 });
});

test("dcp405+ STEP ramp: the current stays after a range change", options, async bb3 => {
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

    // during the ramp: at most the trigger level
    await sleep(500);
    await bb3.write("SENS:CURR:RANG 5");
    const during = await current(bb3);
    if (!(during > 0 && during < 0.04)) {
        throw new Error(`current during the ramp ${during}`);
    }

    await sleep(4000);
    assertNear(await current(bb3), 0.04, { abs: 0.005 });
});
