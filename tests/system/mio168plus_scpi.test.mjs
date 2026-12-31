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

// SCPI commands of the MIO168+ (module-mio168plus scpi.c, cal.c): the trigger
// modes of the analog outputs, their output state and the calibration while
// the trigger is initiated, the analog inputs while the ADC doesn't convert.
// AIN3 is (@305), AOUT1 (@307), AOUT3 (@309).

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";

const slots = { 3: "mio168plus" };

// The test starts when the module answers, BB3+ connects to it a bit later
// (when its status is polled the first time, which also brings the settings of
// the module to BB3+): until then INITiate gives 309. AOUT3 in the function
// generator mode, then INITiate.
async function initiateAout3(bb3) {
    for (let i = 0; ; i++) {
        try {
            await bb3.write("INST:SEL (@309)");
            await bb3.write("VOLT:MODE FUNC");
            await bb3.write("INIT");
            return;
        } catch (err) {
            if (err.code !== 309 || i == 30) {
                throw err;
            }
        }
        await sleep(200);
    }
}

// waits until BB3+ has connected to the module
async function waitConnected(bb3) {
    await bb3.write("TRIG:SOUR BUS");
    await initiateAout3(bb3);
    await bb3.write("ABOR");
    await bb3.write("VOLT:MODE FIX");
}

test("mio168+ VOLT:MODE and CURR:MODE take FIXed and FUNCgen only", { slots }, async bb3 => {
    await waitConnected(bb3);
    await bb3.write("INST:SEL (@307)");
    await bb3.expectError("VOLT:MODE LIST", -224);
    await bb3.expectError("VOLT:MODE STEP", -224);
    await bb3.write("VOLT:MODE FUNC");
    assert.equal(await bb3.queryStr("VOLT:MODE?"), "FUNC");
    await bb3.write("VOLT:MODE FIX");
    assert.equal(await bb3.queryStr("VOLT:MODE?"), "FIX");

    await bb3.write("SOUR:FUNC CURR,(@307)");
    await bb3.expectError("CURR:MODE LIST", -224);
    await bb3.write("CURR:MODE FUNC");
    assert.equal(await bb3.queryStr("CURR:MODE?"), "FUNC");
});

test("mio168+ calibration on and off while the trigger is initiated: 308", { slots }, async bb3 => {
    await waitConnected(bb3);
    // the module takes part in the run
    await bb3.write("VOLT:MODE FUNC");

    await bb3.write("INST:SEL (@307)");
    await bb3.write('CAL ON,"eezbb3"');
    await bb3.write("INIT");
    await bb3.write("INST:SEL (@307)");
    await bb3.expectError('CAL OFF,"eezbb3"', 308);
    assert.equal(await bb3.queryInt("CAL?"), 1);
    await bb3.write("ABOR");
    await bb3.write('CAL OFF,"eezbb3"');
    assert.equal(await bb3.queryInt("CAL?"), 0);

    await bb3.write("INIT");
    await bb3.write("INST:SEL (@307)");
    await bb3.expectError('CAL ON,"eezbb3"', 308);
    await bb3.write("ABOR");
});

test("mio168+ OUTPut of a FUNCgen output while the trigger is initiated: on 308, off aborts", { slots }, async bb3 => {
    await waitConnected(bb3);
    await bb3.write("INST:SEL (@307)");
    await bb3.write("VOLT:MODE FUNC");

    // on is refused, the trigger stays initiated
    await bb3.write("OUTP OFF,(@307)");
    await bb3.write("INIT");
    await bb3.expectError("OUTP ON,(@307)", 308);
    assert.equal(await bb3.queryInt("OUTP? (@307)"), 0);
    // still initiated: refused again
    await bb3.expectError("OUTP ON,(@307)", 308);

    // an output in the FIXed mode is not part of the trigger
    await bb3.write("OUTP ON,(@308)");
    assert.equal(await bb3.queryInt("OUTP? (@308)"), 1);
    await bb3.write("OUTP OFF,(@308)");
    await bb3.write("ABOR");

    // off aborts the trigger: on is accepted again
    await bb3.write("OUTP ON,(@307)");
    await bb3.write("INIT");
    await bb3.write("OUTP OFF,(@307)");
    assert.equal(await bb3.queryInt("OUTP? (@307)"), 0);
    await bb3.write("OUTP ON,(@307)");
    assert.equal(await bb3.queryInt("OUTP? (@307)"), 1);
    await bb3.write("OUTP OFF,(@307)");
    await bb3.write("VOLT:MODE FIX");
});

test("mio168+ CALibration:REMark? while calibrating: the new one, or the saved one of a value", { slots }, async bb3 => {
    await waitConnected(bb3);
    await bb3.write("INST:SEL (@309)");
    const saved = await bb3.queryStr("CAL:REM?");
    await bb3.write("INST:SEL (@307)");
    await bb3.write('CAL ON,"eezbb3"');
    await bb3.write('CAL:REM "edited remark"');
    assert.equal(await bb3.queryStr("CAL:REM?"), "edited remark");
    // the same for all the channels of the module
    await bb3.write("INST:SEL (@309)");
    assert.equal(await bb3.queryStr("CAL:REM?"), "edited remark");
    assert.equal(await bb3.queryStr("CAL:REM? 0"), saved);
    await bb3.write("INST:SEL (@307)");
    await bb3.write('CAL OFF,"eezbb3"');
});

test("mio168+ DIAG:INFO:AFE? and DIAG:INFO:AOUT:ALARm?, the INFOrmation node is optional", { slots }, async bb3 => {
    await bb3.write("INST:SEL (@309)");
    const afe = await bb3.query("DIAG:INFO:AFE?");
    assert.match(afe, /^-?\d+,[01],[01]$/);
    assert.equal(await bb3.query("DIAG:AFE?"), afe);
    const alarm = await bb3.query("DIAG:INFO:AOUT:ALAR?");
    assert.match(alarm, /^[01]$/);
    assert.equal(await bb3.query("DIAG:AOUT:ALAR?"), alarm);
});

// The ADC of the simulator converts for 2 s, then it stops for 2 s, and so on.
test("mio168+ analog inputs have no value while the ADC doesn't convert", { slots, simOnly: true, env: { MIO168PLUS_ADC_STOP_S: "2" } }, async (bb3, t) => {
    const getField = async name => Number.parseFloat(await bb3.query(`DEBU:MOD:FIEL? 3,"${name}"`));
    // AIN3 measures AOUT3
    const getAin3 = async () => Number.parseFloat(await bb3.query("MEAS:VOLT? (@305)"));
    const waitFor = async (get, condition, what, timeoutMs = 6000) => {
        for (const start = performance.now(); ; ) {
            const value = await get();
            if (condition(value)) {
                return value;
            }
            assert.ok(performance.now() - start < timeoutMs, `${what}, now ${value}`);
            await sleep(2);
        }
    };

    await waitConnected(bb3);
    await bb3.write("SENS:ACAN ON");
    await bb3.write("INST:SEL (@309)");
    await bb3.write("VOLT 3");
    await waitFor(getAin3, value => Math.abs(value - 3) < 0.05, "3 V on AIN3");
    await waitFor(() => getField("acan.valid"), valid => valid === 1, "results of the AC analysis");

    await waitFor(getAin3, Number.isNaN, "no value of AIN3 after the ADC stopped");
    const stopped = performance.now();
    await sleep(50);
    assert.ok(Number.isNaN(await getField("ain[2].value")));
    assert.equal(await getField("acan.valid"), 0);
    await bb3.expectError("MEAS:ACAN?", -200);

    // the first value after the start: nothing measured before the stop is in it
    await bb3.write("VOLT 9");
    const value = await waitFor(getAin3, volts => !Number.isNaN(volts), "a value of AIN3 after the ADC started");
    const ms = performance.now() - stopped;
    t.diagnostic(`no value for ${ms.toFixed(0)} ms, then ${value} V`);
    assert.ok(ms > 1500 && ms < 2600, `no value for ${ms} ms`);
    assert.ok(Math.abs(value - 9) < 0.05, `${value} V`);
    assert.equal(await getField("acan.valid"), 0);
    await waitFor(() => getField("acan.valid"), valid => valid === 1, "results of the AC analysis", 1200);

    // the last value stays while the range switches (to 240 V)
    await bb3.write("SENS:VOLT:RANG 3,(@305)");
    for (let i = 0; i < 20; i++) {
        const volts = await getAin3();
        assert.ok(Math.abs(volts - 9) < 0.1, `${volts} V`);
    }
});
