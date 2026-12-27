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

// The CALibration commands of the modules (docs/module_protocol.md, Calibration): CAL ON
// starts the calibration of the whole module, the new points of any number of values of
// any of its channels wait in the module, CAL:SAVE stores all of them with one remark.
// In the simulators AIN3 and AIN4 of the BIO2210 measure AOUT1 and AOUT2, AIN3 of the
// MIO168+ measures AOUT3.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";

const NO_VALUE = -1;
const NOT_CALIBRATED = 0;
const CALIBRATED = 1;
const NOT_USED = 2;
const NEW_POINTS = 3;

const ERROR_NOT_CALIBRATING = 101;
const ERROR_BAD_SEQUENCE = 104;
const ERROR_INVALID_DATA = 109;

const start = bb3 => bb3.write('CAL ON,"eezbb3"');
const stop = bb3 => bb3.write('CAL OFF,"eezbb3"');

async function numbers(bb3, query) {
    const answer = await bb3.query(query);
    return answer === "" || answer === '""' ? [] : answer.split(",").map(Number);
}

const names = async bb3 => [...(await bb3.query("CAL:VAL:CAT?")).matchAll(/"([^"]*)"/g)].map(match => match[1]);

// a point of an output (value: what the meter shows) or of an input (value: undefined)
async function setPoint(bb3, point, level, value) {
    await bb3.write(`CAL:POIN:LEV ${point},${level}`);
    await bb3.write(value === undefined ? "CAL:POIN:DATA" : `CAL:POIN:DATA ${value}`);
}

async function waitNear(bb3, query, expected, abs) {
    let value;
    for (let i = 0; i < 40; i++) {
        value = await bb3.queryFloat(query);
        if (Math.abs(value - expected) <= abs) {
            return;
        }
        await sleep(50);
    }
    assertNear(value, expected, { abs });
}

test("calibration: the calibrated channels and values of a module", { slots: { 1: "dcp405plus", 2: "bio2210", 3: "mio168plus" }, simOnly: true }, async bb3 => {
    await bb3.write("INST:SEL (@101)");
    assert.deepEqual(await numbers(bb3, "CAL:CAT?"), [1]);
    assert.deepEqual(await names(bb3), ["Voltage", "Current 0 - 5 A", "Current 0 - 50 mA"]);
    assert.deepEqual(await numbers(bb3, "CAL:VAL:STAT?"), [NOT_CALIBRATED, NOT_CALIBRATED, NOT_CALIBRATED]);
    // unit, min, max, resolution, the user measures it, in CC mode
    assert.match(await bb3.query("CAL:VAL:INFO? 2"), /^"?A"?,0(\.0+)?,0\.05\d*,[^,]+,0,2$/);
    assert.match(await bb3.query("CAL:VAL:INFO? 0"), /^"?V"?,0(\.0+)?,40(\.0+)?,[^,]+,0,1$/);

    await bb3.write("INST:SEL (@211)");
    assert.deepEqual(await numbers(bb3, "CAL:CAT?"), [3, 4, 5, 6, 7, 8, 9, 10, 11, 12]);
    assert.deepEqual(await names(bb3), ["Voltage 0 - 10 V"]);
    // an input: the module measures it
    await bb3.write("INST:SEL (@203)");
    assert.deepEqual(await names(bb3), ["Voltage 0 - 100 V"]);
    assert.match(await bb3.query("CAL:VAL:INFO?"), /,1,0$/);

    // a channel without a calibration, a value that doesn't exist
    await bb3.write("INST:SEL (@201)");
    await bb3.expectError("CAL:VAL:CAT?", -241);
    await bb3.write("INST:SEL (@211)");
    await bb3.expectError("CAL:VAL:INFO? 1", -224);

    await bb3.write("INST:SEL (@307)");
    assert.deepEqual(await numbers(bb3, "CAL:CAT?"), [3, 4, 5, 6, 7, 8, 9, 10]);
    const ranges = await names(bb3);
    assert.equal(ranges.length, 7, ranges.join("|"));
    assert.equal(ranges.filter(name => name.startsWith("Voltage")).length, 4, ranges.join("|"));
    await bb3.write("INST:SEL (@309)");
    assert.equal((await names(bb3)).length, 1);
});

test("calibration: the commands need the calibration and a selected value", { slots: { 2: "bio2210" }, simOnly: true }, async bb3 => {
    await bb3.write("INST:SEL (@211)");
    for (const command of ["CAL:VAL 0", "CAL:POIN:LEV 1,1", "CAL:POIN:DATA 1", "CAL:POIN:DEL", 'CAL:REM "x"', "CAL:SAVE"]) {
        await bb3.expectError(command, ERROR_NOT_CALIBRATING);
    }
    assert.deepEqual(await numbers(bb3, "CAL:POIN:CAT?"), []);

    await start(bb3);
    await bb3.expectError('CAL ON,"eezbb3"', ERROR_BAD_SEQUENCE);
    assert.equal(await bb3.queryInt("CAL:VAL?"), NO_VALUE);
    await bb3.expectError("CAL:POIN:LEV 1,1", ERROR_BAD_SEQUENCE);
    await bb3.expectError("CAL:VAL 1", -224);
    // the levels to start with: AIN1 (100 V), AIN3 and AIN8 (10 V), AOUT1
    for (const [channel, first, second] of [[203, 5, 50], [205, 1, 9], [210, 1, 9], [211, 0.1, 9.9]]) {
        await bb3.write(`INST:SEL (@${channel})`);
        const suggested = await numbers(bb3, "CAL:POIN:CAT?");
        assert.equal(suggested.length, 4);
        assertNear(suggested[0], first);
        assertNear(suggested[2], second);
        assert.ok(isNaN(suggested[1]) && isNaN(suggested[3]));
    }

    await bb3.write("CAL:VAL 0");
    assert.equal(await bb3.queryInt("CAL:VAL?"), 0);
    // no point was started
    await bb3.expectError("CAL:POIN:DATA 1", ERROR_BAD_SEQUENCE);
    await bb3.expectError("CAL:POIN:LEV 3,1", -224);
    await bb3.expectError("CAL:POIN:LEV 1,1000", -222);

    // both points and a remark are needed, and the points have to be different
    await setPoint(bb3, 1, 1, 1.02);
    await bb3.write('CAL:REM "x"');
    await bb3.expectError("CAL:SAVE", ERROR_BAD_SEQUENCE);
    await setPoint(bb3, 2, 9, 1.02);
    await bb3.expectError("CAL:SAVE", ERROR_INVALID_DATA);
    await bb3.write("CAL:POIN:DEL");
    assert.deepEqual(await numbers(bb3, "CAL:VAL:STAT?"), [NOT_CALIBRATED]);
    await bb3.expectError("CAL:SAVE", ERROR_BAD_SEQUENCE);

    // the points not saved are lost
    await setPoint(bb3, 1, 1, 1.02);
    await setPoint(bb3, 2, 9, 9.18);
    assert.deepEqual(await numbers(bb3, "CAL:VAL:STAT?"), [NEW_POINTS]);
    await stop(bb3);
    assert.deepEqual(await numbers(bb3, "CAL:VAL:STAT?"), [NOT_CALIBRATED]);
});

test("calibration: outputs and inputs of the BIO2210 with one remark", { slots: { 2: "bio2210" }, simOnly: true }, async bb3 => {
    await bb3.write("INST:SEL (@211)");
    await start(bb3);

    // AOUT1 is 2 % higher than set
    await bb3.write("CAL:VAL 0");
    await setPoint(bb3, 1, 1, 1.02);
    await setPoint(bb3, 2, 9, 9.18);
    // at the level of the last point until it is not selected any more
    await waitNear(bb3, "MEAS:VOLT? (@205)", 9, 0.02);
    await bb3.write(`CAL:VAL ${NO_VALUE}`);
    await waitNear(bb3, "MEAS:VOLT? (@205)", 0, 0.02);

    // AIN4 measures 1 V and 9 V when 1.1 V and 9.9 V are applied
    await bb3.write("INST:SEL (@206)");
    await bb3.write("CAL:VAL 0");
    for (const [point, applied, measured] of [[1, 1.1, 1], [2, 9.9, 9]]) {
        await bb3.write("INST:SEL (@212)");
        await bb3.write(`VOLT ${measured}`);
        await bb3.write("INST:SEL (@206)");
        await waitNear(bb3, "CAL:POIN:MEAS?", measured, 0.01);
        await setPoint(bb3, point, applied);
    }
    const points = await numbers(bb3, "CAL:POIN:CAT?");
    [1.1, 1, 9.9, 9].forEach((expected, i) => assertNear(points[i], expected, { abs: 0.01 }));

    // only these two have new points
    for (const [channel, state] of [[205, NOT_CALIBRATED], [206, NEW_POINTS], [211, NEW_POINTS], [212, NOT_CALIBRATED]]) {
        await bb3.write(`INST:SEL (@${channel})`);
        assert.deepEqual(await numbers(bb3, "CAL:VAL:STAT?"), [state], `${channel}`);
    }

    await bb3.write('CAL:REM "one remark"');
    await bb3.write("CAL:SAVE");
    await stop(bb3);
    let date;
    for (const channel of [206, 211]) {
        await bb3.write(`INST:SEL (@${channel})`);
        assert.deepEqual(await numbers(bb3, "CAL:VAL:STAT?"), [CALIBRATED]);
        assert.equal(await bb3.queryStr("CAL:REM?"), "one remark");
        date = date ?? (await bb3.queryInt("CAL:DATE?"));
        assert.ok(date > 0);
        assert.equal(await bb3.queryInt("CAL:DATE?"), date);
    }

    // 5.1 V: 5 V is written to the DAC of AOUT1
    await bb3.write("INST:SEL (@211)");
    await bb3.write("VOLT 5.1");
    await waitNear(bb3, "MEAS:VOLT? (@205)", 5, 0.01);
    await bb3.write("INST:SEL (@212)");
    await bb3.write("VOLT 5");
    await waitNear(bb3, "MEAS:VOLT? (@206)", 5.5, 0.01);

    await bb3.write("INST:SEL (@206)");
    await bb3.write("CAL:STAT OFF");
    assert.deepEqual(await numbers(bb3, "CAL:VAL:STAT?"), [NOT_USED]);
    await waitNear(bb3, "MEAS:VOLT? (@206)", 5, 0.01);
    await bb3.write('CAL:CLE "eezbb3"');
    assert.deepEqual(await numbers(bb3, "CAL:VAL:STAT?"), [NOT_CALIBRATED]);
    assert.equal(await bb3.queryStr("CAL:REM?"), "");
});

test("calibration: the ranges of an output of the MIO168+ in one calibration", { slots: { 3: "mio168plus" }, simOnly: true }, async bb3 => {
    await bb3.write("INST:SEL (@307)");
    const ranges = await names(bb3);
    const current = ranges.findIndex(name => name.startsWith("Current"));
    const mode = await bb3.query("SOUR:FUNC?");
    const range = await bb3.query("SOUR:VOLT:RANG?");
    assert.equal(await bb3.query("OUTP? (@307)"), "0");

    await start(bb3);
    for (const [value, first, second] of [[1, 1, 9], [current, 0.005, 0.019]]) {
        await bb3.write(`CAL:VAL ${value}`);
        assert.equal(await bb3.query("OUTP? (@307)"), "1", ranges[value]);
        await setPoint(bb3, 1, first, first * 1.01);
        await setPoint(bb3, 2, second, second * 1.01);
    }
    // the output is as it was
    await bb3.write(`CAL:VAL ${NO_VALUE}`);
    assert.equal(await bb3.query("OUTP? (@307)"), "0");
    assert.equal(await bb3.query("SOUR:FUNC?"), mode);
    assert.equal(await bb3.query("SOUR:VOLT:RANG?"), range);

    const isNew = (await numbers(bb3, "CAL:VAL:STAT?")).map(state => state === NEW_POINTS);
    assert.deepEqual(isNew, ranges.map((_, i) => i === 1 || i === current));
    // the points of a value that is not selected are dropped
    await bb3.write(`CAL:POIN:DEL ${current}`);
    assert.equal((await numbers(bb3, "CAL:VAL:STAT?"))[current], NOT_CALIBRATED);

    await bb3.write('CAL:REM "AOUT1"');
    await bb3.write("CAL:SAVE");
    await stop(bb3);
    assert.equal((await numbers(bb3, "CAL:VAL:STAT?"))[1], CALIBRATED);
    assert.equal(await bb3.queryStr("CAL:REM? 1"), "AOUT1");
    assert.equal(await bb3.queryStr(`CAL:REM? ${current}`), "");
    const points = await numbers(bb3, "CAL:POIN:CAT? 1");
    [1, 1.01, 9, 9.09].forEach((expected, i) => assertNear(points[i], expected, { abs: 1e-3 }));
    await bb3.write('CAL:CLE "eezbb3"');
    assert.ok((await numbers(bb3, "CAL:VAL:STAT?")).every(state => state === NOT_CALIBRATED));
});

test("calibration: the output of the DCP405+ is on only while a value is selected", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const mode = async expected => {
        for (let i = 0; i < 40 && (await bb3.queryStr("OUTP:MODE?")) !== expected; i++) {
            await sleep(50);
        }
        assert.equal(await bb3.queryStr("OUTP:MODE?"), expected);
    };

    await bb3.write("INST CH1");
    await bb3.write("SIMU:SLOT:LOAD:STAT 1,0");
    await start(bb3);
    assert.equal(await bb3.query("OUTP?"), "0");
    await bb3.expectError("OUTP ON", 108);

    // without a load: the voltage can be calibrated, a current can't
    await bb3.write("CAL:VAL 0");
    assert.equal(await bb3.query("OUTP?"), "1");
    await mode("CV");
    await bb3.write("CAL:POIN:LEV 1,1");
    await bb3.expectError("CAL:POIN:DATA", -109);
    await bb3.write("CAL:POIN:DATA 1.01");
    await bb3.write("CAL:POIN:LEV 2,30");
    await mode("CV");
    await bb3.write("CAL:POIN:DATA 30.1");

    await bb3.write("CAL:VAL 1");
    await bb3.write("CAL:POIN:LEV 1,0.1");
    await sleep(300);
    await bb3.expectError("CAL:POIN:DATA 0.1", -221);

    // a 1 ohm resistor
    await bb3.write("SIMU:SLOT:LOAD 1,RES");
    await bb3.write("SIMU:SLOT:LOAD:PAR 1,RES,1");
    await bb3.write("SIMU:SLOT:LOAD:STAT 1,1");
    await mode("CC");
    await bb3.write("CAL:POIN:DATA 0.101");

    // the output is turned off: the value is not selected any more, its point stays
    await bb3.write("OUTP OFF");
    assert.equal(await bb3.queryInt("CAL:VAL?"), NO_VALUE);
    assert.equal(await bb3.query("OUTP?"), "0");
    assert.equal(await bb3.query("CAL?"), "1");
    await bb3.write('CAL:REM "U"');
    await bb3.expectError("CAL:SAVE", ERROR_BAD_SEQUENCE);
    await bb3.write("CAL:POIN:DEL 1");
    await bb3.write("CAL:SAVE");
    await stop(bb3);
    assert.equal(await bb3.query("OUTP?"), "0");
    assert.deepEqual(await numbers(bb3, "CAL:VAL:STAT?"), [CALIBRATED, NOT_CALIBRATED, NOT_CALIBRATED]);
    assert.equal(await bb3.query("CAL:STAT?"), "1");

    // *RST ends the calibration
    await start(bb3);
    await bb3.write("CAL:VAL 0");
    await bb3.write("*RST");
    await bb3.write("INST CH1");
    assert.equal(await bb3.query("CAL?"), "0");
    assert.equal(await bb3.query("OUTP?"), "0");
    await bb3.write('CAL:CLE "eezbb3"');
});
