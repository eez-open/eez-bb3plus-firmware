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

// The analysis over SCPI, SENSe:ANALysis (src/bb3/analysis/remote_analysis.h): of a DLOG file
// with known harmonics, of the samples of the history, and live. The simulated module measures
// 10 V and a sine of 5 V, 50 Hz.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { MAINS_WAVEFORM, WAVEFORM, makeWaveform } from "../lib/dlog.mjs";

const SCPI_ERROR_MISSING_PARAMETER = -109;
const SCPI_ERROR_SETTINGS_CONFLICT = -221;
const SCPI_ERROR_DATA_OUT_OF_RANGE = -222;
const SCPI_ERROR_ILLEGAL_PARAMETER_VALUE = -224;
const SCPI_ERROR_DATA_CORRUPT = -230;

const slots = { 1: "dcp405plus" };
const env = { DCP405PLUS_TEST_SINE_HZ: "50" };

const getSource = async bb3 => (await bb3.query("SENS:HIST:CAT?")).match(/"([^"]*)","u.mon"/)[1];
const getValues = async (bb3, command) => (await bb3.query(command)).split(",").map(Number);

async function getState(bb3) {
    const [, state, error] = (await bb3.query("SENS:ANAL:STAT?")).match(/^(\w+),"(.*)"$/);
    return { state, error };
}

// Starts it and waits until it is done, or failed: then returns why.
async function analyze(bb3, source) {
    await bb3.write(`SENS:ANAL:SOUR ${source}`);
    await bb3.write("SENS:ANAL:STAR");
    for (const end = Date.now() + 10000; ; await sleep(20)) {
        const { state, error } = await getState(bb3);
        if (state !== "RUNNING") {
            assert.equal(state, error ? "FAILED" : "DONE");
            return error;
        }
        assert.ok(Date.now() < end, "it is still running");
    }
}

async function getSamples(bb3) {
    const [count, rate, time, numInRange] = await getValues(bb3, "SENS:ANAL:SAMP?");
    return { count, rate, time, numInRange };
}

async function getMeasurements(bb3) {
    const parts = (await bb3.query("SENS:ANAL:MEAS?")).split(",");
    return Object.fromEntries(Array.from({ length: parts.length / 2 }, (_, i) => [parts[2 * i], Number(parts[2 * i + 1])]));
}

// by their numbers
async function getHarmonics(bb3) {
    const [count, ...values] = await getValues(bb3, "SENS:ANAL:HARM?");
    assert.equal(values.length, 5 * count);
    return Object.fromEntries(Array.from({ length: count }, (_, i) => {
        const [number, frequency, rms, percent, phase] = values.slice(5 * i, 5 * i + 5);
        return [number, { frequency, rms, percent, phase }];
    }));
}

async function getPower(bb3) {
    const [active, voltage, current, factor] = await getValues(bb3, "SENS:ANAL:POW?");
    return { active, voltage, current, factor };
}

async function getLimits(bb3, limitClass) {
    const answer = await bb3.query(`SENS:ANAL:LIM? ${limitClass}`);
    const [, verdict, numbers, basis, text] = answer.match(/^(\w+),([^"]*),"([^"]*)","([^"]*)"$/);
    const [worst, percent, maxPercent, pohc, pohcLimit, threshold] = numbers.split(",").map(Number);
    return { verdict, worst, percent, maxPercent, pohc, pohcLimit, threshold, basis, text };
}

// by their numbers
async function getLimitsOfHarmonics(bb3, limitClass) {
    const [count, ...values] = (await bb3.query(`SENS:ANAL:LIM:HARM? ${limitClass}`)).split(",");
    assert.equal(values.length, 6 * Number(count));
    return Object.fromEntries(Array.from({ length: Number(count) }, (_, i) => {
        const [number, rms, limit, percent, maxPercent] = values.slice(6 * i, 6 * i + 5).map(Number);
        return [number, { rms, limit, percent, maxPercent, status: values[6 * i + 5] }];
    }));
}

async function getSpectrum(bb3) {
    const { value, data } = await bb3.queryValueAndBlock("SENS:ANAL:SPEC?");
    return { binWidth: value, bins: Array.from({ length: data.length / 4 }, (_, i) => data.readFloatLE(4 * i)) };
}

function checkSine(measurements) {
    assertNear(measurements.MEAN, 10, { abs: 0.01 });
    assertNear(measurements.RMS, Math.hypot(10, 5 / Math.SQRT2), { abs: 0.01 });
    assertNear(measurements.ACRMS, 5 / Math.SQRT2, { abs: 0.01 });
    // (with 20 samples in a period the peaks can be between them)
    assertNear(measurements.PTP, 10, { abs: 0.2 });
    assertNear(measurements.FREQ, 50, { abs: 0.05 });
    assertNear(measurements.PWID, 0.01, { abs: 1e-4 });
}

test("analysis over SCPI: a DLOG file, the settings", { slots, simOnly: true }, async bb3 => {
    // nothing is started
    assert.equal(await bb3.query("SENS:ANAL:SOUR?"), "NONE");
    assert.deepEqual(await getState(bb3), { state: "IDLE", error: "" });
    await bb3.expectError("SENS:ANAL:STAR", SCPI_ERROR_SETTINGS_CONFLICT);
    for (const query of ["SAMP?", "MEAS?", "MEAS? RMS", "HARM?", "THD?", "SPEC?"]) {
        await bb3.expectError(`SENS:ANAL:${query}`, SCPI_ERROR_DATA_CORRUPT);
    }

    const file = await makeWaveform(bb3);
    assert.equal(await analyze(bb3, `FILE,"${file}",1`), "");
    assert.equal(await bb3.query("SENS:ANAL:SOUR?"), `FILE,"${file}",1`);
    assert.deepEqual(await getSamples(bb3), { count: WAVEFORM.numRows, rate: 1000, time: 0, numInRange: WAVEFORM.numRows });
    const measurements = await getMeasurements(bb3);
    assert.equal(Object.keys(measurements).length, 19);
    checkSine(measurements);
    assert.equal(await bb3.queryFloat("SENS:ANAL:MEAS? FREQ"), measurements.FREQ);

    // the second column: H3 is 50 %, H5 25 %
    assert.equal(await analyze(bb3, `FILE,"${file}",2`), "");
    let harmonics = await getHarmonics(bb3);
    // up to the last one below 500 Hz
    assert.deepEqual(Object.keys(harmonics).map(Number), [1, 2, 3, 4, 5, 6, 7, 8, 9]);
    for (const [number, percent] of [[1, 100], [2, 0], [3, 50], [4, 0], [5, 25], [6, 0]]) {
        assertNear(harmonics[number].percent, percent, { abs: 0.01 });
        assertNear(harmonics[number].frequency, 50 * number, { abs: 0.01 });
        assertNear(harmonics[number].rms, percent / 100 / Math.SQRT2, { abs: 1e-4 });
    }
    const thd = 100 * Math.hypot(0.5, 0.25);
    const [thdF, thdN, fundamental] = await getValues(bb3, "SENS:ANAL:THD?");
    assertNear(thdF, thd, { abs: 0.01 });
    assertNear(thdN, thd, { abs: 0.01 });
    assertNear(fundamental, 50, { abs: 0.01 });
    const { binWidth, bins } = await getSpectrum(bb3);
    assertNear((bins.length - 1) * binWidth, 500, { rel: 1e-6 });
    assert.equal(Math.round(bins.indexOf(Math.max(...bins)) * binWidth), 50);
    assertNear(bins[Math.round(150 / binWidth)], 0.5 / Math.SQRT2, { rel: 0.1 });

    // the settings are for the next start
    for (const [command, value, answer, byDefault] of [["WIND", "FLATtop", "FLAT", "BHAR"], ["HARM:METH", "FFT", "FFT", "SYNC"], ["HARM:COUN", "3", "3", "40"], ["FUND", "150 HZ", "150", "AUTO"]]) {
        assert.equal(await bb3.query(`SENS:ANAL:${command}?`), byDefault);
        await bb3.write(`SENS:ANAL:${command} ${value}`);
        assert.equal(await bb3.query(`SENS:ANAL:${command}?`), answer);
    }
    assert.equal(Object.keys(await getHarmonics(bb3)).length, 9);
    assert.equal(await analyze(bb3, `FILE,"${file}",2,1,3`), "");
    assert.equal(await bb3.query("SENS:ANAL:SOUR?"), `FILE,"${file}",2,1,3`);
    assert.deepEqual(await getSamples(bb3), { count: 2000, rate: 1000, time: 1, numInRange: 2000 });
    harmonics = await getHarmonics(bb3);
    assert.deepEqual(Object.values(harmonics).map(h => Math.round(h.frequency)), [150, 300, 450]);
    await bb3.write("SENS:ANAL:FUND AUTO");
    assert.equal(await bb3.query("SENS:ANAL:FUND?"), "AUTO");

    // fewer samples than a spectrum needs
    assert.equal(await analyze(bb3, `FILE,"${file}",1,0,0.01`), "");
    assert.equal((await getSamples(bb3)).count, 10);
    assert.equal(await bb3.query("SENS:ANAL:HARM?"), "0");
    assert.equal(await bb3.query("SENS:ANAL:THD?"), "nan,nan,nan");
    assert.equal(await bb3.query("SENS:ANAL:MEAS? FREQ"), "nan");
    await bb3.expectError("SENS:ANAL:SPEC?", SCPI_ERROR_DATA_CORRUPT);

    // why it fails
    assert.equal(await analyze(bb3, 'FILE,"/nope.dlog",1'), "There is no such file");
    assert.equal(await analyze(bb3, `FILE,"${file}",3`), "There is no such column");
    assert.equal(await analyze(bb3, `FILE,"${file}",1,100,101`), "Nothing was recorded in this time");
    await bb3.expectError("SENS:ANAL:MEAS?", SCPI_ERROR_DATA_CORRUPT);

    // the parameters
    for (const [parameters, error] of [
        ["OTHER", SCPI_ERROR_ILLEGAL_PARAMETER_VALUE], ["NONE", SCPI_ERROR_ILLEGAL_PARAMETER_VALUE], [`FILE,"${file}"`, SCPI_ERROR_MISSING_PARAMETER],
        [`FILE,"${file}",0`, SCPI_ERROR_DATA_OUT_OF_RANGE], [`FILE,"${file}",1,2`, SCPI_ERROR_MISSING_PARAMETER], [`FILE,"${file}",1,2,1`, SCPI_ERROR_DATA_OUT_OF_RANGE],
        ['HIST,"a","b",2,1', SCPI_ERROR_DATA_OUT_OF_RANGE], ['LIVE,"a","b",0,1', SCPI_ERROR_DATA_OUT_OF_RANGE], ['LIVE,"a","b",16000,17', SCPI_ERROR_DATA_OUT_OF_RANGE]
    ]) {
        await bb3.expectError(`SENS:ANAL:SOUR ${parameters}`, error);
    }
    await bb3.expectError("SENS:ANAL:HARM:COUN 101", SCPI_ERROR_DATA_OUT_OF_RANGE);
    await bb3.expectError("SENS:ANAL:FUND 0", SCPI_ERROR_DATA_OUT_OF_RANGE);
    assert.equal(await bb3.query("SENS:ANAL:SOUR?"), `FILE,"${file}",1,100,101`);

    await bb3.write("*RST");
    assert.equal(await bb3.query("SENS:ANAL:SOUR?"), "NONE");
    assert.equal(await bb3.query("SENS:ANAL:HARM:COUN?"), "40");
    assert.deepEqual(await getState(bb3), { state: "IDLE", error: "" });
});

test("analysis over SCPI: a file with gaps and more than a million rows", { slots, simOnly: true }, async bb3 => {
    const PERIOD = 1e-4;
    const NUM_ROWS = 2500000;
    // U: parts of another amplitude and frequency, a row without a value between them; the second part is the longest one
    const GAPS = [100000, 1400000];
    const PARTS = [{ amplitude: 1, frequency: 100 }, { amplitude: 3.9, frequency: 50 }, { amplitude: 4, frequency: 200 }];
    const getU = row => {
        if (GAPS.includes(row)) {
            return NaN;
        }
        const { amplitude, frequency } = PARTS[GAPS.filter(gap => gap < row).length];
        return 3 + amplitude * Math.sin(2 * Math.PI * frequency * (row + 0.3) * PERIOD);
    };
    // I: without a gap, the first 1.5 million rows are 2 A and the rest a square of 0 and 2 A
    const getI = row => row < 1500000 ? 2 : row % 100 < 25 ? 2 : 0;
    const file = await makeWaveform(bb3, {
        frequency: 1 / (2 * Math.PI), period: PERIOD, numRows: NUM_ROWS,
        getValues: time => {
            const row = Math.round(time / PERIOD);
            return [getU(row), getI(row)];
        }
    });
    const getExpected = (getValue, from, to) => {
        let [count, sum, sumOfSquares, min, max] = [0, 0, 0, Infinity, -Infinity];
        for (let row = from; row < to; row++) {
            const value = getValue(row);
            if (!Number.isNaN(value)) {
                count++;
                sum += value;
                sumOfSquares += value * value;
                min = Math.min(min, value);
                max = Math.max(max, value);
            }
        }
        return { count, mean: sum / count, rms: Math.sqrt(sumOfSquares / count), min, max };
    };
    const check = async (getValue, from, to) => {
        const measurements = await getMeasurements(bb3);
        const expected = getExpected(getValue, from, to);
        assertNear(measurements.MEAN, expected.mean, { abs: 1e-5 });
        assertNear(measurements.RMS, expected.rms, { rel: 1e-5 });
        assertNear(measurements.MIN, expected.min, { abs: 1e-5 });
        assertNear(measurements.MAX, expected.max, { abs: 1e-5 });
        assert.equal((await getSamples(bb3)).numInRange, expected.count);
        return measurements;
    };

    // the measurements are of all the rows
    assert.equal(await analyze(bb3, `FILE,"${file}",1`), "");
    let measurements = await check(getU, 0, NUM_ROWS);
    // the average of the periods of the last two parts, the first one is too low to have edges
    assertNear(measurements.PER, (130 + 110) / (130 * 50 + 110 * 200), { rel: 1e-3 });
    // the spectrum is of the longest part
    const harmonics = await getHarmonics(bb3);
    assertNear(harmonics[1].frequency, 50, { rel: 1e-6 });
    assertNear(harmonics[1].rms, 3.9 / Math.SQRT2, { rel: 1e-5 });
    const { count, time } = await getSamples(bb3);
    assert.ok(count >= 262144 && count <= 1299999, `${count}`);
    assertNear(time + count * PERIOD, 1400000 * PERIOD, { abs: PERIOD });

    // a part of the time, with one of the gaps
    assert.equal(await analyze(bb3, `FILE,"${file}",1,9,11`), "");
    await check(getU, 90000, 110000);
    // the first one of two that are as long, less the row without a value
    assertNear((await getHarmonics(bb3))[1].frequency, 100, { rel: 1e-5 });

    assert.equal(await analyze(bb3, `FILE,"${file}",2`), "");
    measurements = await check(getI, 0, NUM_ROWS);
    assertNear(measurements.FREQ, 100, { rel: 1e-6 });
    assertNear(measurements.PDUT, 25, { rel: 1e-2 });

    // the power: of all the samples of the current with a voltage, also where the voltage has a gap and the current has none
    await bb3.write("SENS:ANAL:VOLT COL,1");
    assert.equal(await analyze(bb3, `FILE,"${file}",2,9,11`), "");
    const power = await getPower(bb3);
    const voltage = getExpected(getU, 90000, 110000);
    assertNear(power.current, 2, { rel: 1e-5 });
    assertNear(power.voltage, voltage.rms, { rel: 1e-5 });
    assertNear(power.active, 2 * voltage.mean, { rel: 1e-5 });
});

test("analysis over SCPI: the power and the limits of a file", { slots, simOnly: true }, async bb3 => {
    for (const query of ["POW?", "LIM? A", "LIM:HARM? A"]) {
        await bb3.expectError(`SENS:ANAL:${query}`, SCPI_ERROR_DATA_CORRUPT);
    }
    const file = await makeWaveform(bb3, MAINS_WAVEFORM);
    const { harmonics } = MAINS_WAVEFORM;
    const CURRENT_RMS = Math.hypot(...Object.values(harmonics));

    // without the voltage: only the classes that don't need the power
    assert.equal(await bb3.query("SENS:ANAL:VOLT?"), "NONE");
    assert.equal(await analyze(bb3, `FILE,"${file}",2`), "");
    assert.deepEqual(await getPower(bb3), { active: NaN, voltage: NaN, current: NaN, factor: NaN });
    let limits = await getLimits(bb3, "A");
    assert.deepEqual([limits.verdict, limits.worst, limits.basis, limits.maxPercent], ["PASS", 11, "Class A", NaN]);
    assertNear(limits.percent, 100 * harmonics[11] / 0.33, { abs: 0.1 });
    assertNear(limits.threshold, 0.006 * CURRENT_RMS, { rel: 1e-3 });
    assert.match(limits.text, /without it no 150 % check/);
    limits = await getLimits(bb3, "D");
    assert.deepEqual([limits.verdict, limits.worst, limits.percent], ["NONE", 0, NaN]);
    assert.match(limits.text, /needs the active power/);
    assert.equal(await bb3.query("SENS:ANAL:LIM:HARM? D"), "0");

    // with it, all of them after one analysis
    await bb3.write("SENS:ANAL:VOLT COL,1");
    assert.equal(await bb3.query("SENS:ANAL:VOLT?"), "COL,1");
    assert.equal(await analyze(bb3, `FILE,"${file}",2`), "");
    const power = await getPower(bb3);
    assertNear(power.active, 230, { rel: 1e-4 });
    assertNear(power.voltage, 230, { rel: 1e-4 });
    assertNear(power.current, CURRENT_RMS, { rel: 1e-4 });
    assertNear(power.factor, 1 / CURRENT_RMS, { rel: 1e-4 });
    assert.deepEqual([(await getLimits(bb3, "A")).verdict, (await getLimits(bb3, "B")).verdict, (await getLimits(bb3, "C")).verdict], ["PASS", "PASS", "FAIL"]);
    limits = await getLimits(bb3, "D");
    assert.deepEqual([limits.verdict, limits.worst], ["FAIL", 11]);
    assertNear(limits.percent, 100 * harmonics[11] / (0.35e-3 * 230), { abs: 0.1 });
    assertNear(limits.pohc, 0, { abs: 1e-4 });
    assert.ok(limits.pohcLimit > 0);
    let ofHarmonics = await getLimitsOfHarmonics(bb3, "D");
    // the odd ones from H3 to H39
    assert.deepEqual(Object.keys(ofHarmonics).map(Number), Array.from({ length: 19 }, (_, i) => 3 + 2 * i));
    for (const [number, perWatt, status] of [[3, 3.4e-3, "PASS"], [5, 1.9e-3, "PASS"], [7, 1e-3, "PASS"], [9, 0.5e-3, "PASS"], [11, 0.35e-3, "FAIL"]]) {
        const harmonic = ofHarmonics[number];
        assertNear(harmonic.rms, harmonics[number], { rel: 1e-3 });
        assertNear(harmonic.limit, perWatt * 230, { rel: 1e-3 });
        assertNear(harmonic.percent, 100 * harmonic.rms / harmonic.limit, { rel: 1e-3 });
        assert.deepEqual([harmonic.maxPercent, harmonic.status], [NaN, status], `H${number}`);
    }
    assert.equal(ofHarmonics[13].status, "DISREGARDED");
    assert.equal(Object.keys(await getLimitsOfHarmonics(bb3, "A")).length, 39);

    // as the standard measures: with the highest smoothed value
    assert.equal(await bb3.query("SENS:ANAL:HARM:SMO?"), "0");
    await bb3.write("SENS:ANAL:HARM:SMO ON");
    assert.equal(await bb3.query("SENS:ANAL:HARM:SMO?"), "1");
    await bb3.write("SENS:ANAL:HARM:METH IEC");
    assert.equal(await analyze(bb3, `FILE,"${file}",2`), "");
    limits = await getLimits(bb3, "D");
    assert.deepEqual([limits.verdict, limits.worst, limits.text], ["FAIL", 11, ""]);
    assertNear(limits.maxPercent, limits.percent, { abs: 1 });

    // fewer harmonics are measured than there are limits
    await bb3.write("SENS:ANAL:HARM:COUN 9");
    assert.equal(await analyze(bb3, `FILE,"${file}",2`), "");
    limits = await getLimits(bb3, "D");
    assert.equal(limits.verdict, "INCOMPLETE");
    assert.match(limits.text, /^Not checked from H11 on/);
    ofHarmonics = await getLimitsOfHarmonics(bb3, "D");
    assert.deepEqual([ofHarmonics[11].status, ofHarmonics[11].rms], ["UNMEASURED", NaN]);

    // the voltage itself: it has no power and no limits
    assert.equal(await analyze(bb3, `FILE,"${file}",1`), "");
    assert.ok(Number.isNaN((await getPower(bb3)).active));
    limits = await getLimits(bb3, "A");
    assert.deepEqual([limits.verdict, limits.text], ["NONE", "The limits are of a current in A"]);

    // a wrong voltage
    await bb3.write("SENS:ANAL:VOLT COL,2");
    assert.equal(await analyze(bb3, `FILE,"${file}",2`), "The voltage is not in V");
    await bb3.write("SENS:ANAL:VOLT COL,3");
    assert.equal(await analyze(bb3, `FILE,"${file}",2`), "There is no such column of the voltage");
    await bb3.write('SENS:ANAL:VOLT FIEL,"a","b"');
    assert.equal(await bb3.query("SENS:ANAL:VOLT?"), 'FIEL,"a","b"');
    await bb3.expectError("SENS:ANAL:STAR", SCPI_ERROR_SETTINGS_CONFLICT);

    // the parameters
    for (const [command, error] of [
        ["VOLT COL,0", SCPI_ERROR_DATA_OUT_OF_RANGE], ["VOLT COL", SCPI_ERROR_MISSING_PARAMETER], ['VOLT FIEL,"a"', SCPI_ERROR_MISSING_PARAMETER],
        ["LIM? E", SCPI_ERROR_ILLEGAL_PARAMETER_VALUE], ["LIM?", SCPI_ERROR_MISSING_PARAMETER], ["LIM:HARM?", SCPI_ERROR_MISSING_PARAMETER]
    ]) {
        await bb3.expectError(`SENS:ANAL:${command}`, error);
    }
    await bb3.write("*RST");
    assert.deepEqual([await bb3.query("SENS:ANAL:VOLT?"), await bb3.query("SENS:ANAL:HARM:SMO?")], ["NONE", "0"]);
});

test("analysis over SCPI: live and the history", { slots, env, simOnly: true }, async bb3 => {
    await sleep(2500);
    const source = await getSource(bb3);

    // as many samples as asked for, at the rate asked for
    assert.equal(await analyze(bb3, `LIVE,"${source}","u.mon",16000,0.5`), "");
    let samples = await getSamples(bb3);
    assert.deepEqual([samples.count, samples.rate], [8000, 16000]);
    assertNear(samples.time, Date.now() / 1000 - 0.5, { abs: 1 });
    checkSine(await getMeasurements(bb3));
    assertNear((await getHarmonics(bb3))[1].rms, 5 / Math.SQRT2, { abs: 0.01 });

    // the power is of two streams; the most the field has
    assert.equal(await analyze(bb3, `LIVE,"${source}","p.mon",1000000,0.05`), "");
    samples = await getSamples(bb3);
    assertNear(samples.count / samples.rate, 0.05, { abs: 1e-3 });
    assert.ok(samples.rate < 1000000);

    // the power of a current: 0.5 A and 10 V with the sine
    const checkPower = async () => {
        const power = await getPower(bb3);
        assertNear(power.active, 5, { abs: 0.05 });
        assertNear(power.voltage, Math.hypot(10, 5 / Math.SQRT2), { abs: 0.01 });
        assertNear(power.current, 0.5, { abs: 0.01 });
        assertNear(power.factor, power.active / power.voltage / power.current, { abs: 1e-3 });
    };
    const switchOn = async () => {
        for (const command of ["INST:SEL CH1", "VOLT 5", "CURR 1", "OUTP ON,(@101)"]) {
            await bb3.write(command);
        }
        await sleep(500);
    };
    await switchOn();
    await bb3.write(`SENS:ANAL:VOLT FIEL,"${source}","u.mon"`);
    assert.equal(await analyze(bb3, `LIVE,"${source}","i.mon",16000,0.5`), "");
    assert.equal((await getSamples(bb3)).count, 8000);
    await checkPower();
    await bb3.write(`SENS:ANAL:VOLT FIEL,"${source}","p.mon"`);
    assert.equal(await analyze(bb3, `LIVE,"${source}","i.mon",16000,0.5`), "The voltage is not in V");
    await bb3.write(`SENS:ANAL:VOLT FIEL,"${source}","nope"`);
    assert.match(await analyze(bb3, `LIVE,"${source}","i.mon",16000,0.5`), /no such field of the voltage/);
    // of a voltage it is not used
    assert.equal(await analyze(bb3, `LIVE,"${source}","u.mon",16000,0.1`), "");
    await bb3.write("SENS:ANAL:VOLT NONE");

    // a new start and *RST drop the one that is running
    await bb3.write(`SENS:ANAL:SOUR LIVE,"${source}","u.mon",1000,60`);
    await bb3.write("SENS:ANAL:STAR");
    assert.equal((await getState(bb3)).state, "RUNNING");
    await bb3.expectError("SENS:ANAL:MEAS?", SCPI_ERROR_DATA_CORRUPT);
    assert.equal(await analyze(bb3, `LIVE,"${source}","u.mon",2000,0.2`), "");
    assert.deepEqual([(await getSamples(bb3)).count, (await getSamples(bb3)).rate], [400, 2000]);
    await bb3.write(`SENS:ANAL:SOUR LIVE,"${source}","u.mon",1000,60`);
    await bb3.write("SENS:ANAL:STAR");
    await bb3.write("*RST");
    assert.equal((await getState(bb3)).state, "IDLE");

    // a module that is reloaded, a field that is not there
    await bb3.write(`SENS:ANAL:SOUR LIVE,"${source}","u.mon",1000,60`);
    await bb3.write("SENS:ANAL:STAR");
    await sleep(300);
    await bb3.write("DEBU:MOD:REL 1");
    for (const end = Date.now() + 5000; (await getState(bb3)).state === "RUNNING"; await sleep(50)) {
        assert.ok(Date.now() < end, "it goes on without the module");
    }
    assert.deepEqual(await getState(bb3), { state: "FAILED", error: "The module was restarted" });
    assert.match(await analyze(bb3, `LIVE,"${source}","nope",1000,1`), /no such field/);
    assert.match(await analyze(bb3, 'LIVE,"nope","u.mon",1000,1'), /no such field/);

    // the history: only its summary, then a fast rule
    await sleep(2500);
    const now = () => Date.now() / 1000;
    assert.equal(await analyze(bb3, `HIST,"${source}","u.mon",${now() - 2},${now()}`), "Only the 1 s summary was recorded in this time");
    assert.equal(await analyze(bb3, `HIST,"${source}","u.mon",1000,1001`), "Nothing was recorded in this time");
    assert.equal(await analyze(bb3, `HIST,"${source}","nope",1000,1001`), "There is no history of this trace");
    await bb3.write(`SENS:HIST:RULE "${source}","fast","u.mon","",0.001,0,0,0,0`);
    await sleep(3000);
    const to = now() - 0.5;
    assert.equal(await analyze(bb3, `HIST,"${source}","u.mon",${to - 1},${to}`), "");
    samples = await getSamples(bb3);
    assertNear(samples.count, 1000, { abs: 2 });
    // (measured, by the clock of BB3+)
    assertNear(samples.rate, 1000, { rel: 5e-5 });
    assertNear(samples.time, to - 1, { abs: 0.01 });
    checkSine(await getMeasurements(bb3));

    // the power, both have the same rule (*RST switched the output off)
    await switchOn();
    await bb3.write(`SENS:ANAL:VOLT FIEL,"${source}","u.mon"`);
    await bb3.write(`SENS:HIST:RULE "${source}","fast","u.mon,i.mon","",0.001,0,0,0,0`);
    await sleep(2500);
    const end = now() - 0.5;
    assert.equal(await analyze(bb3, `HIST,"${source}","i.mon",${end - 1},${end}`), "");
    await checkPower();
    await bb3.write(`SENS:ANAL:VOLT FIEL,"${source}","nope"`);
    assert.equal(await analyze(bb3, `HIST,"${source}","i.mon",${end - 1},${end}`), "There is no history of the voltage");
});

test("analysis over SCPI: a recording", { slots, env, simOnly: true }, async bb3 => {
    await sleep(1000);
    const source = await getSource(bb3);
    for (const command of [
        "INST:SEL CH1", "VOLT 5", "CURR 1", "OUTP ON,(@101)",
        'SENS:DLOG:ITEM1 "U",(@101)', 'SENS:DLOG:ITEM2 "I",(@101)', "SENS:DLOG:PER 0.0005", "SENS:DLOG:TIME 2", "INIT:DLOG"
    ]) {
        await bb3.write(command);
    }
    let recording;
    for (const end = Date.now() + 10000; ; await sleep(100)) {
        const [, id, from, to, state] = (await bb3.query("SENS:HIST:REC:CAT?")).match(/^1,(\d+),"",([\d.]+),([\d.]+),.*,"(\w+)",""$/) ?? [];
        recording = { id, from: Number(from), to: Number(to) };
        if (state === "DONE") {
            break;
        }
        assert.ok(Date.now() < end, "the recording");
    }
    const { id, from, to } = recording;

    // all of it
    assert.equal(await analyze(bb3, `REC,${id},"${source}","u.mon"`), "");
    assert.equal(await bb3.query("SENS:ANAL:SOUR?"), `REC,${id},"${source}","u.mon"`);
    let samples = await getSamples(bb3);
    assert.equal(samples.count, 4000);
    assertNear(samples.rate, 2000, { rel: 1e-4 });
    assertNear(samples.time, from, { abs: 1e-3 });
    checkSine(await getMeasurements(bb3));

    // a part of it
    assert.equal(await analyze(bb3, `REC,${id},"${source}","u.mon",${from + 0.5},${from + 1.5}`), "");
    samples = await getSamples(bb3);
    assertNear(samples.count, 2000, { abs: 1 });
    assertNear(samples.time, from + 0.5, { abs: 1e-3 });

    // the voltage of a current is of the same recording
    await bb3.write(`SENS:ANAL:VOLT FIEL,"${source}","u.mon"`);
    assert.equal(await analyze(bb3, `REC,${id},"${source}","i.mon"`), "");
    const power = await getPower(bb3);
    assertNear(power.active, 5, { abs: 0.05 });
    assertNear(power.voltage, Math.hypot(10, 5 / Math.SQRT2), { abs: 0.01 });
    await bb3.write(`SENS:ANAL:VOLT FIEL,"${source}","p.mon"`);
    assert.equal(await analyze(bb3, `REC,${id},"${source}","i.mon"`), "The recording has no such field of the voltage");
    await bb3.write("SENS:ANAL:VOLT NONE");

    assert.equal(await analyze(bb3, `REC,${id},"${source}","p.mon"`), "The recording has no such field");
    assert.equal(await analyze(bb3, `REC,${id},"${source}","u.mon",${to + 10},${to + 11}`), "Nothing was recorded in this time");
    assert.equal(await analyze(bb3, `REC,${Number(id) + 1},"${source}","u.mon"`), "There is no such recording");
    await bb3.expectError(`SENS:ANAL:SOUR REC,${id}`, SCPI_ERROR_MISSING_PARAMETER);
    await bb3.expectError(`SENS:ANAL:SOUR REC,${id},"${source}","u.mon",${from}`, SCPI_ERROR_MISSING_PARAMETER);
});

// The clocks of the two modules are 600 ppm apart: with the rate that they tell, the frequency
// of the same sine would be 50.015 Hz and 49.985 Hz, and after 10 s they would be 6 ms apart.
test("analysis over SCPI: the rate by the clock of BB3+", {
    slots: { 1: "dcp405plus", 2: "dcp405plus" }, simOnly: true,
    env: { ...env, DCP405PLUS_SLOT1_ADC_PPM: "-300", DCP405PLUS_SLOT2_ADC_PPM: "300" }
}, async bb3 => {
    await sleep(2500);
    const sources = [...(await bb3.query("SENS:HIST:CAT?")).matchAll(/"([^"]*)","u.mon"/g)].map(match => match[1]);
    assert.equal(sources.length, 2);
    const check = async (source, ppm) => {
        assertNear((await getSamples(bb3)).rate, 1000 * (1 + ppm * 1e-6), { rel: 5e-5 });
        assertNear((await getMeasurements(bb3)).FREQ, 50, { abs: 0.004 });
    };
    const order = [[sources[0], -300], [sources[1], 300]];

    for (const [source] of order) {
        await bb3.write(`SENS:HIST:RULE "${source}","fast","u.mon","",0.001,0,0,0,0`);
    }
    for (const [source, ppm] of order) {
        assert.equal(await analyze(bb3, `LIVE,"${source}","u.mon",1000,3`), "");
        await check(source, ppm);
    }
    await sleep(3000);
    const to = Date.now() / 1000 - 0.5;
    for (const [source, ppm] of order) {
        assert.equal(await analyze(bb3, `HIST,"${source}","u.mon",${to - 4},${to}`), "");
        await check(source, ppm);
    }
});
