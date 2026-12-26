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

// The recordings of the field history (src/bb3/history/recordings.cpp): INITiate:DLOG without a
// file and SENSe:HISTory:RECording, and the DLOG file that is made along with one.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { DatabaseSync } from "node:sqlite";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { DATA_TYPE_BIT, ROW_TYPE_INTERVAL, readRecording } from "../lib/dlog.mjs";
import { FRAME_SCPI_DONE, PushClient, parseHistoryData } from "../lib/push.mjs";

const SCPI_ERROR_MASS_STORAGE_ERROR = -250;
const SCPI_ERROR_CHARACTER_DATA_TOO_LONG = -144;
const SCPI_ERROR_EXECUTION_ERROR = -200;
const SCPI_ERROR_DATA_OUT_OF_RANGE = -222;
const SCPI_ERROR_TOO_MUCH_DATA = -223;
const SCPI_ERROR_ILLEGAL_PARAMETER_VALUE = -224;
const SCPI_ERROR_DLOG_NOT_IDLE = 752;
const SCPI_ERROR_PUSH_PORT_ONLY = 773;

const FRAME_HISTORY_DATA = 11;
const FRAME_HISTORY_STATISTICS = 12;

// a sine of 5 V over 10 V
const SINE_HZ = 2;
const env = { DCP405PLUS_TEST_SINE_HZ: `${SINE_HZ}`, MIO168PLUS_TEST_SINE_HZ: `${SINE_HZ}` };

// the records are written to the disk every 10 s
const WRITE_PERIOD_MS = 10000;

const now = () => Date.now() / 1000;

// the values of an answer, the quoted ones as strings, the others as numbers
function parse(answer) {
    return [...answer.matchAll(/"((?:[^"]|"")*)"|([^,]+)/g)].map(([, text, number]) =>
        text !== undefined ? text.replaceAll('""', '"') : parseFloat(number)
    );
}

// the number of the rows, then their values
async function queryRows(bb3, command, names) {
    const [count, ...values] = parse(await bb3.query(command));
    const result = [];
    for (let i = 0; i + names.length <= values.length; i += names.length) {
        result.push(Object.fromEntries(names.map((name, j) => [name, values[i + j]])));
    }
    assert.equal(result.length, count);
    return result;
}

const getRecordings = bb3 =>
    queryRows(bb3, "SENS:HIST:REC:CAT?", ["id", "name", "from", "to", "trigger", "period", "columns", "size", "state", "file"]);
const getFields = (bb3, id) => queryRows(bb3, `SENS:HIST:REC:FIEL? ${id}`, ["source", "field", "bit", "label", "unit", "color", "channel", "bits"]);
const POINT = ["time", "length", "min", "max", "avg", "valid"];
const getSamples = (bb3, id, source, field, from, to, points = 10000) =>
    queryRows(bb3, `SENS:HIST:REC:DATA? ${id},"${source}","${field}",${from},${to},${points}`, POINT);
const getHistory = (bb3, source, field, from, to, points = 10000) =>
    queryRows(bb3, `SENS:HIST:DATA? "${source}","${field}",${from},${to},${points}`, POINT);
const getEvents = bb3 =>
    queryRows(bb3, `SENS:HIST:EVEN? 0,${now() + 10},1000`, ["time", "type", "source", "slot", "channel", "field", "value", "text"]);

async function waitFor(condition, what, timeoutMs = 10000) {
    for (const end = Date.now() + timeoutMs; Date.now() < end; await sleep(100)) {
        const result = await condition();
        if (result) {
            return result;
        }
    }
    assert.fail(`timeout: ${what}`);
}

// the source of the slot, once it is recorded
async function getSource(bb3, slot) {
    return (await waitFor(async () => (await getEvents(bb3)).findLast(e => e.type === "MODULE_STARTED" && e.slot === slot), `module ${slot}`)).source;
}

async function setItems(bb3, ...items) {
    await bb3.write("SENS:DLOG:CLE");
    for (const [i, [label, channel]] of items.entries()) {
        await bb3.write(`SENS:DLOG:ITEM${i + 1} "${label}",(@${channel})`);
    }
}

// the newest one, once it has the state
const waitForState = (bb3, state, timeoutMs) =>
    waitFor(async () => {
        const [recording] = await getRecordings(bb3);
        return recording?.state === state && recording;
    }, state, timeoutMs);

async function exportRecording(bb3, id, args = "") {
    const file = path.join(bb3.sim.stateDir, "storage", "Recordings", "export.dlog");
    await bb3.write(`SENS:HIST:REC:EXP ${id},"/Recordings/export.dlog"${args}`);
    await waitFor(async () => {
        const [state] = parse(await bb3.query("SENS:HIST:EXP?"));
        assert.ok(state === "RUNNING" || state === "DONE", state);
        return state === "DONE";
    }, "the export");
    return readRecording(file);
}

const getRecordingFolders = (bb3, source) => {
    const folder = path.join(bb3.sim.stateDir, "history", "samples", source, "recordings");
    return fs.existsSync(folder) ? fs.readdirSync(folder) : [];
};

// The amplitude, the phase (radians) and the mean of the sine of samples at i * period.
function fitSine(values, period) {
    // whole periods of the sine
    const count = Math.round(Math.floor(values.length * period * SINE_HZ) / SINE_HZ / period);
    let re = 0;
    let im = 0;
    let sum = 0;
    for (let i = 0; i < count; i++) {
        const angle = 2 * Math.PI * SINE_HZ * i * period;
        re += values[i] * Math.cos(angle);
        im += values[i] * Math.sin(angle);
        sum += values[i];
    }
    return { amplitude: (2 * Math.hypot(re, im)) / count, phase: Math.atan2(re, im), mean: sum / count };
}

const phaseDifference = (a, b) => Math.atan2(Math.sin(a - b), Math.cos(a - b));

// the values in the rows that are not NAN, they are without a gap
function getColumn(dlog, i) {
    const values = dlog.rows.map(row => row.values[i]);
    const last = values.findLastIndex(value => !Number.isNaN(value));
    const first = values.findIndex(value => !Number.isNaN(value));
    assert.ok(first >= 0 && first <= 2 && last >= values.length - 3, `column ${i}: ${first} - ${last} of ${values.length}`);
    const column = values.slice(first, last + 1);
    assert.ok(column.every(value => !Number.isNaN(value)), `column ${i} has gaps`);
    return { first, values: column };
}

const slots = { 1: "dcp405plus" };

test("recordings: start, end, list, data, name, export and delete", { slots, env, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    assert.deepEqual(await getRecordings(bb3), []);
    await bb3.write("SIMU:PIN1 ON");
    await setItems(bb3, ["U", 101], ["DIN1", 0], ["DIN2", 0]);
    await bb3.write("SENS:DLOG:PER 0.02");
    await bb3.write("SENS:DLOG:TIME 3");
    await bb3.write('SENS:DLOG:NAME "say ""hello"""');
    await bb3.write('SENS:DLOG:TRAC:REM "a comment"');
    assert.equal(await bb3.query("SENS:DLOG:NAME?"), '"say ""hello"""');
    const started = now();
    await bb3.write("INIT:DLOG");
    await bb3.expectError("INIT:DLOG", SCPI_ERROR_DLOG_NOT_IDLE);
    await bb3.expectError("SENS:DLOG:PER 1", SCPI_ERROR_DLOG_NOT_IDLE);
    const [running] = await getRecordings(bb3);
    assert.deepEqual([running.name, running.period, running.columns, running.state], ['say "hello"', 0.02, 3, "RUNNING"]);
    const { id } = running;
    // the name is only of this recording
    assert.equal(await bb3.query("SENS:DLOG:NAME?"), '""');
    await bb3.expectError(`SENS:HIST:REC:DEL ${id}`, SCPI_ERROR_EXECUTION_ERROR);
    await bb3.expectError(`SENS:HIST:REC:EXP ${id},"/Recordings/export.dlog"`, SCPI_ERROR_EXECUTION_ERROR);
    await waitFor(async () => (await getRecordings(bb3))[0].from > 0, "the start");
    await sleep(1000);
    // it can be read while it runs, up to the last samples
    const [{ from, to }] = await getRecordings(bb3);
    assertNear(from, started, { abs: 3 });
    const readyTime = now();
    const ready = await getSamples(bb3, id, source, "u.mon", from, readyTime + 1);
    assertNear(ready.at(-1).time, readyTime, { abs: 0.5 });
    assert.ok(to > from && to <= ready.at(-1).time + 0.1, `${to - from}`);
    ready.forEach((sample, i) => assertNear(sample.time, from + i * 0.02, { abs: 1e-3 }));
    await bb3.write('SENS:DLOG:TRAC:BOOK "here"');

    const recording = await waitForState(bb3, "DONE");
    assertNear(recording.to - recording.from, 3, { abs: 1e-5 });
    assert.equal(recording.trigger, recording.from);
    assert.ok(recording.size > 0);
    const fields = await getFields(bb3, id);
    assert.deepEqual(fields.map(({ color, ...field }) => field), [
        { source, field: "u.mon", bit: 0, label: "U", unit: "V", channel: 1, bits: 0 },
        { source: "bb3", field: "din", bit: 1, label: "DIN", unit: "", channel: 1, bits: 3 },
        { source: "bb3", field: "din", bit: 2, label: "DIN", unit: "", channel: 1, bits: 3 },
    ]);
    assert.match(fields[0].color, /^\w+=#[0-9a-fA-F]{6}/);
    // samples at the start + i * period
    const samples = await getSamples(bb3, id, source, "u.mon", recording.from - 1, recording.to + 1);
    assert.equal(samples.length, 150);
    samples.forEach((sample, i) => {
        assertNear(sample.time, recording.from + i * 0.02, { abs: 2e-5 });
        assertNear(sample.length, 0.02, { rel: 1e-3 });
    });
    const sine = fitSine(samples.map(s => s.avg), 0.02);
    // the average of 20 ms of a sine of 2 Hz
    assertNear(sine.amplitude, 5 * 0.9974, { abs: 0.01 });
    assertNear(sine.mean, 10, { abs: 0.01 });
    // the history shows them too (the times are rounded, so not from the first one)
    const history = await getHistory(bb3, source, "u.mon", recording.from + 0.01, recording.to);
    assert.deepEqual(history.slice(0, 140).map(s => s.avg), samples.slice(1, 141).map(s => s.avg));

    const events = (await getEvents(bb3)).filter(e => e.type.startsWith("RECORDING") || e.type === "BOOKMARK");
    assert.deepEqual(events.map(e => [e.type, e.text, e.type === "BOOKMARK" || e.value === id]), [
        ["RECORDING_STARTED", 'say "hello"', true],
        ["BOOKMARK", "here", true],
        ["RECORDING_STOPPED", 'say "hello"', true],
    ]);
    assertNear(events[0].time, recording.from, { abs: 1e-3 });
    assertNear(events[2].time, recording.to, { abs: 1e-3 });

    const dlog = await exportRecording(bb3, id);
    assert.deepEqual([dlog.rows.length, dlog.comment, dlog.bookmarks.map(b => b.text)], [150, "a comment", ["here"]]);
    assert.deepEqual(dlog.columns.map(c => [c.label, c.slot, c.dataType === DATA_TYPE_BIT]), [["U", 1, false], ["DIN1", undefined, true], ["DIN2", undefined, true]]);
    dlog.rows.forEach(({ valid, values }, i) => {
        assert.ok(valid);
        assertNear(values[0], samples[i].avg, { abs: 1e-3 });
        assert.deepEqual(values.slice(1), [1, 0]);
    });
    assert.equal((await exportRecording(bb3, id, ",0.5")).rows.length, 6);

    await bb3.write(`SENS:HIST:REC:NAME ${id},"other"`);
    assert.equal((await getRecordings(bb3))[0].name, "other");
    // deleting the history leaves it, and it is not a part of its limits
    await bb3.write(`SENS:HIST:DEL 0,${Math.floor(now())},""`);
    assert.equal((await getSamples(bb3, id, source, "u.mon", recording.from, recording.to)).length, 150);
    assert.equal(parse(await bb3.query("SENS:HIST:LIM?"))[5], recording.size);
    assert.deepEqual(getRecordingFolders(bb3, source), [`${id}`]);
    await bb3.write(`SENS:HIST:REC:DEL ${id}`);
    assert.deepEqual(await getRecordings(bb3), []);
    assert.deepEqual([getRecordingFolders(bb3, source), getRecordingFolders(bb3, "bb3")], [[], []]);
    assert.deepEqual(await getHistory(bb3, source, "u.mon", recording.from, recording.to), []);
    await bb3.expectError(`SENS:HIST:REC:DEL ${id}`, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
});

test("recordings: the sample at a time and the measurements of a time range", { slots, env, simOnly: true }, async bb3 => {
    const PERIOD = 0.02;
    const source = await getSource(bb3, 1);
    await setItems(bb3, ["U", 101], ["DIN1", 0]);
    await bb3.write(`SENS:DLOG:PER ${PERIOD}`);
    await bb3.write("SENS:DLOG:TIME 4");
    // the samples of a slow rule before it
    await bb3.write(`SENS:HIST:RULE "${source}","slow","u.mon","",1,0,0,0,0`);
    await sleep(6000);
    await bb3.write("INIT:DLOG");
    const { id, from, to } = await waitForState(bb3, "DONE");
    // (the time of samples that are not written yet gets more exact with the ones after them)
    await sleep(2500);
    const samples = await getSamples(bb3, id, source, "u.mon", from - 1, to + 1);
    assert.equal(samples.length, 200);

    const getSampleAt = (time, field = "u.mon", fieldSource = source) => queryRows(bb3, `SENS:HIST:SAMP? "${fieldSource}","${field}",${time}`, POINT);
    const getRecordingSampleAt = (time, field = "u.mon", fieldSource = source) =>
        queryRows(bb3, `SENS:HIST:REC:SAMP? ${id},"${fieldSource}","${field}",${time}`, POINT);
    for (const [i, part] of [[0, 0.05], [10, 0.5], [77, 0.95], [199, 0.9]]) {
        const time = samples[i].time + part * PERIOD;
        assert.deepEqual(await getRecordingSampleAt(time), [samples[i]]);
        assert.deepEqual(await getSampleAt(time), [samples[i]], "the history has the same one");
    }
    const [bits] = await getRecordingSampleAt(from + 1, "din", "bb3");
    assert.deepEqual([bits.min, bits.max, bits.avg], [0, 0, NaN]);
    // before the recording: the sample of the rule
    assert.deepEqual(await getRecordingSampleAt(from - 2), []);
    const [slowSample] = await getSampleAt(from - 2);
    assertNear(slowSample.length, 1, { abs: 1e-3 });
    assert.ok(slowSample.time <= from - 2 && slowSample.time > from - 3.001);
    assert.ok(slowSample.min < 6 && slowSample.max > 14 && Math.abs(slowSample.avg - 10) < 0.1);
    assert.deepEqual(await getSampleAt(1000), []);

    const NAMES = ["mean", "min", "max", "integral", "time", "count", "rms", "acRms", "top", "base", "amplitude", "overshoot", "undershoot",
        "frequency", "period", "riseTime", "fallTime", "positiveWidth", "negativeWidth", "positiveDuty", "negativeDuty"];
    const parseStatistics = answer => {
        const values = parse(answer);
        assert.equal(values.length, NAMES.length);
        return Object.fromEntries(NAMES.map((name, i) => [name, values[i]]));
    };
    const getStatistics = async (start, end, args = "") => parseStatistics(await bb3.query(`SENS:HIST:STAT? "${source}","u.mon",${start},${end}${args}`));
    const getRecordingStatistics = async (start, end, args = "") =>
        parseStatistics(await bb3.query(`SENS:HIST:REC:STAT? ${id},"${source}","u.mon",${start},${end}${args}`));
    const checkBasic = (measured, points) => {
        const time = points.reduce((sum, p) => sum + p.valid, 0);
        const integral = points.reduce((sum, p) => sum + p.avg * p.valid, 0);
        assertNear(measured.time, time, { abs: 1e-4 });
        assertNear(measured.integral, integral, { rel: 1e-4 });
        assertNear(measured.mean, integral / time, { rel: 1e-5 });
        assertNear(measured.min, Math.min(...points.map(p => p.min)), { abs: 1e-5 });
        assertNear(measured.max, Math.max(...points.map(p => p.max)), { abs: 1e-5 });
    };
    // from the middle of a sample to the middle of another one, both are measured or none
    const getMiddle = i => samples[i].time + PERIOD / 2;
    const MARGIN = 1e-5;
    for (const [first, last] of [[10, 135], [0, 199], [64, 127], [50, 51]]) {
        for (const get of [getRecordingStatistics, getStatistics]) {
            for (const [start, end, measured] of [
                [getMiddle(first) - MARGIN, getMiddle(last) + MARGIN, samples.slice(first, last + 1)],
                [getMiddle(first) + MARGIN, getMiddle(last) - MARGIN, samples.slice(first + 1, last)],
            ]) {
                const statistics = await get(start, end);
                if (measured.length === 0) {
                    assert.ok(statistics.time === 0 && statistics.count === 0 && Number.isNaN(statistics.mean));
                    continue;
                }
                checkBasic(statistics, measured);
                assert.equal(statistics.count, measured.length);
                assertNear(statistics.rms, Math.sqrt(measured.reduce((sum, p) => sum + p.avg * p.avg, 0) / measured.length), { rel: 1e-5 });
                if (measured.length > 100) {
                    assertNear(statistics.frequency, SINE_HZ, { rel: 0.01 });
                    assertNear(statistics.amplitude, 10, { rel: 0.02 });
                }
                const withoutSamples = await get(start, end, ",OFF");
                checkBasic(withoutSamples, measured);
                assert.ok(withoutSamples.count === 0 && Number.isNaN(withoutSamples.rms) && Number.isNaN(withoutSamples.frequency));
            }
        }
    }

    // before the recording: the samples of the rule with their middle in the range, the minimum and the maximum are of
    // the readings
    const slow = (await getHistory(bb3, source, "u.mon", from - 5, from)).filter(p => p.length > 0.9 && p.time + 0.5 < from);
    assert.ok(slow.length >= 4 && slow.every(p => p.min < 6 && p.max > 14), JSON.stringify(slow));
    const slowMiddle = i => slow[i].time + 0.5;
    let measured = await getStatistics(slowMiddle(0) - 0.01, slowMiddle(2) + 0.01);
    checkBasic(measured, slow.slice(0, 3));
    assert.equal(measured.count, 3);
    measured = await getStatistics(slowMiddle(0) + 0.01, slowMiddle(2) + 0.01);
    checkBasic(measured, slow.slice(1, 3));
    // the samples of both
    const start = slowMiddle(1) - 0.01;
    measured = await getStatistics(start, getMiddle(49) + MARGIN);
    checkBasic(measured, [...slow.slice(1), ...samples.slice(0, 50)]);
    assert.equal(measured.count, slow.length - 1 + 50);
    assert.deepEqual(parse(await bb3.query(`SENS:HIST:INT? "${source}","u.mon",${start},${getMiddle(49) + MARGIN}`)), [measured.integral, measured.time]);
    // and over more than a minute
    measured = await getStatistics(start - 70, to);
    assert.ok(measured.count >= 200 + slow.length && measured.max > 14);
    // a recording is only its samples
    checkBasic(await getRecordingStatistics(from - 70, to + 70), samples);

    for (const command of [
        `SENS:HIST:SAMP? "${source}","nope",1`,
        `SENS:HIST:STAT? "${source}","nope",0,1`,
        'SENS:HIST:STAT? "bb3","din",0,1',
        `SENS:HIST:REC:SAMP? 1000,"${source}","u.mon",1`,
        `SENS:HIST:REC:SAMP? 0,"${source}","u.mon",1`,
        `SENS:HIST:REC:SAMP? ${id},"${source}","i.mon",1`,
        `SENS:HIST:REC:STAT? 1000,"${source}","u.mon",0,1`,
        `SENS:HIST:REC:STAT? ${id},"bb3","din",0,1`,
    ]) {
        await bb3.expectError(command, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    }
    await bb3.expectError(`SENS:HIST:STAT? "${source}","u.mon",2,1`, SCPI_ERROR_DATA_OUT_OF_RANGE);
    await bb3.expectError(`SENS:HIST:SAMP? "${source}","u.mon",-1`, SCPI_ERROR_DATA_OUT_OF_RANGE);
});

test("recordings: the data as frames of the push port", { slots, env, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    await setItems(bb3, ["U", 101], ["DIN2", 0]);
    await bb3.write("SENS:DLOG:PER 0.02");
    await bb3.write("SENS:DLOG:TIME 2");
    await bb3.write("INIT:DLOG");
    const { id, from, to } = await waitForState(bb3, "DONE");
    const range = `${from - 1},${to + 1}`;
    await bb3.expectError(`SENS:HIST:REC:REQ 1,${id},"${source}","u.mon",${range}`, SCPI_ERROR_PUSH_PORT_ONLY);

    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        const request = async (answerId, args) => {
            assert.deepEqual(await push.command(`SENS:HIST:REC:REQ ${answerId},${args}`), []);
            const frame = await waitFor(() => push.frames.find(([type, payload]) =>
                type === FRAME_HISTORY_DATA && payload.readUInt32LE(0) === answerId), `the answer ${answerId}`);
            return parseHistoryData(frame[1]);
        };
        // the same points as DATA?, all the samples and fewer points
        for (const [answerId, points] of [[1, 1000000], [2, 7]]) {
            const answer = await request(answerId, `${id},"${source}","u.mon",${range},${points}`);
            assert.equal(answer.error, 0);
            const got = answer.segments.flatMap(s => s.points);
            const expected = await getSamples(bb3, id, source, "u.mon", from - 1, to + 1, Math.min(points, 10000));
            assert.equal(got.length, expected.length);
            assert.equal(points > 7, got.length === 100);
            got.forEach((point, i) => {
                for (const name of ["min", "max", "avg"]) {
                    assertNear(point[name], expected[i][name], { abs: 1e-4 });
                }
            });
        }
        // the recording has one of the bits
        const bits = await request(3, `${id},"bb3","din",${range}`);
        assert.equal(bits.error, 0);
        assert.equal(bits.segments.flatMap(s => s.points).length, 100);
        // not in it, no such recording
        for (const [answerId, args] of [[4, `${id},"${source}","i.mon"`], [5, `1000,"${source}","u.mon"`]]) {
            assert.deepEqual(await request(answerId, `${args},${range}`), { id: answerId, error: SCPI_ERROR_ILLEGAL_PARAMETER_VALUE, segments: [] });
        }
        assert.deepEqual(await push.command(`SENS:HIST:REC:REQ 6,0,"${source}","u.mon",${range}`), [SCPI_ERROR_ILLEGAL_PARAMETER_VALUE]);
    } finally {
        push.close();
    }
});

test("recordings: the measurements as frames of the push port", { slots, env, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    await setItems(bb3, ["U", 101]);
    await bb3.write("SENS:DLOG:PER 0.02");
    await bb3.write("SENS:DLOG:TIME 2");
    await bb3.write("INIT:DLOG");
    const { id, from, to } = await waitForState(bb3, "DONE");
    const field = `"${source}","u.mon"`;
    for (const command of [`REQ:STAT 1,${field},${from},${to}`, `REC:REQ:STAT 1,${id},${field},${from},${to}`, "REQ:STAT:ABOR 1"]) {
        await bb3.expectError(`SENS:HIST:${command}`, SCPI_ERROR_PUSH_PORT_ONLY);
    }

    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        const getAnswers = answerId => push.frames
            .filter(([type, payload]) => type === FRAME_HISTORY_STATISTICS && payload.readUInt32LE(0) === answerId)
            .map(([, payload]) => {
                assert.equal(payload.length, 7 + 21 * 8);
                return { error: payload.readInt16LE(4), isPartial: payload[6], values: Array.from({ length: 21 }, (_, i) => payload.readDoubleLE(7 + i * 8)) };
            });
        const request = async (command, answerId, args) => {
            assert.deepEqual(await push.command(`SENS:HIST:${command} ${answerId},${args}`), []);
            await waitFor(() => getAnswers(answerId).length > 0, `the answer ${answerId}`);
            const [{ error, isPartial, values }] = getAnswers(answerId);
            assert.equal(isPartial, 0);
            return { error, values };
        };
        // the same as STATistics?
        let answerId = 4294967295;
        for (const [prefix, args] of [["", field], ["REC:", `${id},${field}`]]) {
            for (const range of [`${from},${to}`, `${from + 0.5},${to - 0.7}`, `${from},${to},OFF`]) {
                const { error, values } = await request(`${prefix}REQ:STAT`, answerId--, `${args},${range}`);
                assert.equal(error, 0);
                const expected = parse(await bb3.query(`SENS:HIST:${prefix}STAT? ${args},${range}`));
                values.forEach((value, i) => assertNear(Number.isNaN(value) ? 0 : value, Number.isNaN(expected[i]) ? 0 : expected[i], { abs: 1e-6, rel: 1e-6 }));
                assert.equal(Number.isNaN(values[6]), range.endsWith("OFF"));
            }
        }
        // not in it, no such recording, nothing at this time
        for (const args of [`${id},"${source}","i.mon"`, `1000,${field}`]) {
            const { error, values } = await request("REC:REQ:STAT", answerId--, `${args},${from},${to}`);
            assert.equal(error, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            assert.ok(Number.isNaN(values[0]) && values[4] === 0);
        }
        const { error, values } = await request("REQ:STAT", answerId--, `${field},0,1`);
        assert.ok(error === 0 && Number.isNaN(values[0]) && values[4] === 0);
        assert.deepEqual(await push.command(`SENS:HIST:REQ:STAT 6,${field},2,1`), [SCPI_ERROR_DATA_OUT_OF_RANGE]);
        assert.deepEqual(await push.command(`SENS:HIST:REC:REQ:STAT 6,0,${field},0,1`), [SCPI_ERROR_ILLEGAL_PARAMETER_VALUE]);

        // Many at once: each one is answered once, but not after it was aborted.
        const commands = Array.from({ length: 100 }, (_, i) => `SENS:HIST:REQ:STAT ${100 + i},${field},${from},${to}`);
        commands.push("SENS:HIST:REQ:STAT:ABOR 199", "SENS:HIST:REQ:STAT:ABOR 5");
        const getDone = () => push.frames.filter(([type]) => type === FRAME_SCPI_DONE);
        const numDone = getDone().length + commands.length;
        push.socket.write(commands.join("\n") + "\n");
        await waitFor(() => getDone().length === numDone, "the commands");
        const numAnswers = getAnswers(199).length;
        await waitFor(() => getAnswers(198).length > 0, "all the answers");
        await sleep(300);
        for (let i = 100; i < 199; i++) {
            assert.equal(getAnswers(i).length, 1, `${i}`);
        }
        assert.ok(numAnswers <= 1 && getAnswers(199).length === numAnswers);
        assert.deepEqual(getAnswers(5), []);
    } finally {
        push.close();
    }
});

test("recordings: a computed field", { slots, env, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    for (const command of ["INST:SEL CH1", "VOLT 5", "CURR 1", "OUTP ON,(@101)"]) {
        await bb3.write(command);
    }
    await sleep(500);
    await setItems(bb3, ["P", 101], ["U", 101], ["I", 101]);
    await bb3.write("SENS:DLOG:PER 0.001");
    await bb3.write("SENS:DLOG:TIME 1");
    await bb3.write('INIT:DLOG "/Recordings/power.dlog"');
    const { id, from, to } = await waitForState(bb3, "DONE");
    const read = field => getSamples(bb3, id, source, field, from - 1, to + 1);
    const p = await read("p.mon");
    const u = await read("u.mon");
    const i = await read("i.mon");
    assert.deepEqual([p.length, u.length, i.length], [1000, 1000, 1000]);
    p.forEach((sample, n) => assertNear(sample.avg, u[n].avg * i[n].avg, { abs: 0.02 }));
    // (10 V with a sine of 5 V, 0.5 A)
    assertNear(Math.max(...p.map(s => s.avg)), 7.5, { abs: 0.1 });

    // the file has it too
    const dlog = readRecording(path.join(bb3.sim.stateDir, "storage", "Recordings", "power.dlog"));
    assert.deepEqual(dlog.columns.map(c => c.label), ["P", "U", "I"]);
    getColumn(dlog, 0).values.forEach((value, n) => assertNear(value, p[n].avg, { abs: 0.05 }));
});

test("recordings: ABORt, the errors of the commands", { slots, env, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    await setItems(bb3);
    await bb3.expectError("INIT:DLOG", SCPI_ERROR_EXECUTION_ERROR);
    await setItems(bb3, ["U", 101]);
    await bb3.write("SENS:DLOG:TIME 100");
    await bb3.write("INIT:DLOG");
    await waitFor(async () => (await getRecordings(bb3))[0].from > 0, "the start");
    await sleep(1500);
    await bb3.write("ABOR:DLOG");
    // all of it is there at once
    const [recording] = await getRecordings(bb3);
    assert.equal(recording.state, "DONE");
    const samples = await getSamples(bb3, recording.id, source, "u.mon", 0, now());
    assertNear(samples.length * 0.02, recording.to - recording.from, { abs: 0.041 });
    assert.ok(samples.length >= 60);

    // armed, then ended without a trigger: no recording
    await bb3.write("TRIG:DLOG:SOUR BUS");
    await bb3.write("INIT:DLOG");
    assert.deepEqual((await getRecordings(bb3)).map(r => r.state), ["ARMED", "DONE"]);
    await bb3.write("ABOR:DLOG");
    assert.equal((await getRecordings(bb3)).length, 1);
    await bb3.write("ABOR:DLOG");

    const { id } = recording;
    const nope = SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    await bb3.expectError("SENS:DLOG:BEF 61", SCPI_ERROR_DATA_OUT_OF_RANGE);
    await bb3.expectError("SENS:DLOG:BEF -1", SCPI_ERROR_DATA_OUT_OF_RANGE);
    await bb3.expectError(`SENS:DLOG:NAME "${"x".repeat(129)}"`, SCPI_ERROR_CHARACTER_DATA_TOO_LONG);
    await bb3.expectError("SENS:HIST:REC:FIEL? 1000", nope);
    await bb3.expectError(`SENS:HIST:REC:DATA? 1000,"${source}","u.mon",0,1`, nope);
    await bb3.expectError(`SENS:HIST:REC:DATA? ${id},"${source}","i.mon",0,1`, nope);
    await bb3.expectError('SENS:HIST:REC:EXP 1000,"/Recordings/export.dlog"', nope);
    await bb3.expectError('SENS:HIST:REC:EXP 0,"/Recordings/export.dlog"', nope);
    await bb3.expectError(`SENS:HIST:REC:EXP ${id},"/Recordings/export.dlog",1e-9`, SCPI_ERROR_DATA_OUT_OF_RANGE);
    await bb3.expectError('SENS:HIST:REC:NAME 1000,"x"', nope);
    await bb3.expectError(`SENS:HIST:REC:SAVE "x",0,1,"${source}","u.mon"`, nope);
    await bb3.expectError(`SENS:HIST:REC:SAVE "x",0,${now()},"${source}","nope"`, nope);
    await bb3.expectError(`SENS:HIST:REC:SAVE "x",2,1,"${source}","u.mon"`, SCPI_ERROR_DATA_OUT_OF_RANGE);
});

test("recordings: a trigger with and without the time before it", { slots, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    await setItems(bb3, ["U", 101], ["DIN1", 0]);
    await bb3.write("INST:SEL CH1");
    await bb3.write("CURR 1");
    await bb3.write("VOLT 1");
    await bb3.write("OUTP ON,(@101)");
    await bb3.write("SENS:DLOG:PER 0.01");
    await bb3.write("SENS:DLOG:TIME 2");
    await bb3.write("SENS:DLOG:BEF 1.5");
    assert.equal(await bb3.queryFloat("SENS:DLOG:BEF?"), 1.5);
    await bb3.write("TRIG:DLOG:SOUR PIN1");
    await bb3.write("INIT:DLOG");
    await sleep(4000);
    await bb3.expectError("*TRG", -211);
    assert.equal((await getRecordings(bb3))[0].state, "ARMED");
    // the step is 0.5 s before the trigger
    await bb3.write("VOLT 5");
    await sleep(500);
    const before = now();
    await bb3.write("SIMU:PIN1 ON");
    const after = now();
    const recording = await waitForState(bb3, "DONE");
    assert.ok(recording.trigger > before - 0.02 && recording.trigger < after + 0.1, `${recording.trigger} ${before} ${after}`);
    assertNear(recording.trigger - recording.from, 1.5, { abs: 1e-5 });
    assertNear(recording.to - recording.trigger, 2, { abs: 1e-5 });
    const samples = await getSamples(bb3, recording.id, source, "u.mon", 0, now());
    assert.equal(samples.length, 350);
    const step = samples.find(s => s.avg > 3).time;
    assertNear(recording.trigger - step, 0.5, { abs: 0.1 });
    assertNear(samples[0].avg, 1, { abs: 0.05 });
    // the edge of the input is at the trigger
    const din = await getSamples(bb3, recording.id, "bb3", "din", 0, now());
    assert.equal(din.length, 350);
    assertNear(din.find(s => s.max === 1).time, recording.trigger, { abs: 0.05 });

    // without it, the trigger over SCPI
    await bb3.write("SENS:DLOG:BEF 0");
    await bb3.write("TRIG:DLOG:SOUR BUS");
    await bb3.write("INIT:DLOG");
    await sleep(1500);
    await bb3.write("*TRG");
    const second = await waitForState(bb3, "DONE");
    assert.ok(second.id > recording.id);
    assertNear(second.from, second.trigger, { abs: 1e-5 });
    assert.equal((await getSamples(bb3, second.id, source, "u.mon", 0, now())).length, 200);
    await bb3.write("INIT:DLOG");
    await bb3.write("TRIG:DLOG");
    // (the streams are not ready so soon)
    const third = await waitForState(bb3, "DONE");
    assert.ok(third.id > second.id && third.trigger <= third.from);
    assertNear(third.to - third.from, 2, { abs: 1e-5 });
});

const getFile = (bb3, name) => path.join(bb3.sim.stateDir, "storage", "Recordings", name);

// The recording, its DLOG file and the export.
async function recordFile(bb3, period, duration) {
    await bb3.write(`SENS:DLOG:PER ${period}`);
    await bb3.write(`SENS:DLOG:TIME ${duration}`);
    await bb3.write("TRIG:DLOG:SOUR IMM");
    await bb3.write('INIT:DLOG "/Recordings/file.dlog"');
    await sleep(duration * 1000);
    const recording = await waitForState(bb3, "DONE");
    assert.equal(recording.file, "/Recordings/file.dlog");
    return { recording, file: readRecording(getFile(bb3, "file.dlog")), exported: await exportRecording(bb3, recording.id) };
}

test("recordings: the DLOG file of more modules, and the export", { slots: { 1: "dcp405plus", 2: "dcp405plus", 4: "mio168plus" }, env, simOnly: true, timeout: 180000 }, async bb3 => {
    await getSource(bb3, 4);
    const items = [["U", 101], ["U", 201], ["AIN1", 403], ["DIN1", 401]];
    await setItems(bb3, ...items);
    // by the clock of BB3+, and by the one of a module
    for (const period of [0.02, 0.001]) {
        const { recording, file, exported } = await recordFile(bb3, period, 6);
        assertNear(recording.to - recording.from, 6, { abs: 1e-5 });
        assert.deepEqual(file.columns, exported.columns);
        assert.deepEqual([file.columns.map(c => [c.label, c.slot]), file.startTime], [items.map(([label, channel]) => [label, Math.floor(channel / 100)]), exported.startTime]);
        for (const dlog of [file, exported]) {
            assert.equal(dlog.rowType, ROW_TYPE_INTERVAL);
            assert.equal(dlog.rows.length, 6 / period);
            assertNear(dlog.period, period, { rel: 1e-3 });
            assertNear(dlog.duration, 6, { rel: 1e-3 });
            assert.ok(dlog.xMin === 0 && dlog.rows.every(row => row.valid));
        }
        const [mine, other] = [file, exported].map(dlog =>
            items.slice(0, 3).map((_, i) => {
                const { first, values } = getColumn(dlog, i);
                const sine = fitSine(values, period);
                return { ...sine, phase: sine.phase - 2 * Math.PI * SINE_HZ * first * period };
            })
        );
        mine.forEach((sine, i) => {
            assertNear(sine.amplitude, other[i].amplitude, { rel: 1e-3 });
            assertNear(sine.mean, other[i].mean, { rel: 1e-3 });
            // in ms, the nearest reading can be another one
            const difference = (phaseDifference(sine.phase, other[i].phase) / (2 * Math.PI * SINE_HZ)) * 1000;
            assert.ok(Math.abs(difference) < (period < 0.005 ? 1.1 : 0.1), `column ${i}, ${period} s: ${difference} ms`);
        });
    }
});

test("recordings: at full speed the rows of the file are the readings", { slots, env, simOnly: true }, async bb3 => {
    await getSource(bb3, 1);
    await setItems(bb3, ["U", 101], ["I", 101]);
    const { recording, file, exported } = await recordFile(bb3, "MIN", 1);
    const [{ source }] = await getFields(bb3, recording.id);
    const samples = [];
    for (let time = recording.from; time < recording.to; time += 0.05) {
        samples.push(...(await getSamples(bb3, recording.id, source, "u.mon", time, Math.min(time + 0.05, recording.to))));
    }
    const values = samples.map(s => Math.fround(s.avg));
    assertNear(values.length, Math.round(1 / file.period), { abs: 2 });
    for (const dlog of [file, exported]) {
        assertNear(dlog.rows.length, values.length, { abs: 1 });
        const column = dlog.rows.map(row => row.values[0]);
        // (the times of the answers are rounded, the first one can be left out)
        const first = [0, 1].find(i => values.slice(0, 1000).every((value, j) => value === column[i + j]));
        assert.ok(first !== undefined, "the same readings");
        const count = Math.min(column.length - first, values.length);
        assert.deepEqual(column.slice(first, first + count), values.slice(0, count));
        assert.ok(dlog.rows.every(row => !Number.isNaN(row.values[1])));
    }
    const count = Math.min(file.rows.length, exported.rows.length);
    assert.deepEqual(exported.rows.slice(0, count), file.rows.slice(0, count));
});

test("recordings: the file with bookmarks and the time before the trigger", { slots, env, simOnly: true }, async bb3 => {
    await getSource(bb3, 1);
    await setItems(bb3, ["U", 101], ["DIN1", 0]);
    for (const command of ["SENS:DLOG:PER 0.01", "SENS:DLOG:TIME 2", "SENS:DLOG:BEF 1.5", 'SENS:DLOG:NAME "a name"', "TRIG:DLOG:SOUR BUS"]) {
        await bb3.write(command);
    }
    await bb3.write('INIT:DLOG "/Recordings/file.dlog"');
    await bb3.expectError("INIT:DLOG", SCPI_ERROR_DLOG_NOT_IDLE);
    await bb3.expectError('INIT:DLOG:TRAC "/Recordings/trace.dlog"', SCPI_ERROR_DLOG_NOT_IDLE);
    await sleep(3000);
    assert.ok(!fs.existsSync(getFile(bb3, "file.dlog")), "no file before the trigger");
    await bb3.write("*TRG");
    await sleep(500);
    await bb3.write('SENS:DLOG:TRAC:BOOK "after"');
    const recording = await waitForState(bb3, "DONE");
    const events = (await getEvents(bb3)).filter(e => e.type === "BOOKMARK");
    assert.equal(events.length, 1);
    for (const dlog of [readRecording(getFile(bb3, "file.dlog")), await exportRecording(bb3, recording.id)]) {
        assert.deepEqual([dlog.rows.length, dlog.comment, dlog.bookmarks.map(b => b.text)], [350, "a name", ["after"]]);
        assertNear(dlog.xMin, -1.5, { abs: 1e-5 });
        assertNear(dlog.bookmarks[0].row, (events[0].time - recording.from) / 0.01, { abs: 1 });
    }

    // ended before its time, the file is complete when the command returns; the next one replaces it
    await bb3.write("SENS:DLOG:TIME 100");
    await bb3.write("TRIG:DLOG:SOUR IMM");
    await bb3.write('INIT:DLOG "/Recordings/file.dlog"');
    await bb3.write('SENS:DLOG:TRAC:BOOK "at once"');
    await sleep(2000);
    await bb3.write("ABOR:DLOG");
    const file = readRecording(getFile(bb3, "file.dlog"));
    const [second, first] = await getRecordings(bb3);
    assert.deepEqual([second.state, second.file, first.id, first.file], ["DONE", "/Recordings/file.dlog", recording.id, ""]);
    assertNear(file.rows.length * 0.01, second.to - second.from, { abs: 0.02 });
    assert.ok(file.rows.length > 100);
    assert.deepEqual(file.bookmarks, [{ row: 0, text: "at once" }]);

    // without a place for the file there is no recording
    await bb3.expectError('INIT:DLOG "/nope/file.dlog"', SCPI_ERROR_MASS_STORAGE_ERROR);
    assert.equal((await getRecordings(bb3)).length, 2);
});

test("recordings: the file is moved and deleted, the samples after 7 days", { slots, env, simOnly: true, timeout: 120000 }, async bb3 => {
    const sim = bb3.sim;
    const source = await getSource(bb3, 1);
    await setItems(bb3, ["U", 101]);
    await bb3.write("SENS:DLOG:TIME 1");
    for (const name of ["a", "b", "c"]) {
        await bb3.write(`INIT:DLOG "/Recordings/${name}.dlog"`);
        await waitFor(async () => (await getRecordings(bb3))[0].state === "DONE", name);
    }
    const getFiles = async scpi => (await getRecordings(scpi)).map(r => r.file);
    assert.deepEqual(await getFiles(bb3), ["/Recordings/c.dlog", "/Recordings/b.dlog", "/Recordings/a.dlog"]);
    await bb3.write('MMEM:MOVE "/Recordings/a.dlog","/Recordings/d.dlog"');
    await bb3.write('MMEM:DEL "/Recordings/b.dlog"');
    await waitFor(async () => (await getFiles(bb3))[1] === "", "the deleted file");
    // the samples of the one without the file stay
    const [c, b, d] = await getRecordings(bb3);
    assert.deepEqual([c.file, d.file, b.size > 0], ["/Recordings/c.dlog", "/Recordings/d.dlog", true]);
    // deleting a recording leaves its file
    await bb3.write(`SENS:HIST:REC:DEL ${c.id}`);
    assert.ok(fs.existsSync(getFile(bb3, "c.dlog")));
    await sim.stop(bb3);
    bb3.close();

    // 8 days later
    const database = new DatabaseSync(path.join(sim.stateDir, "history", "history.db"));
    for (const column of ["from_time", "to_time", "trigger_time"]) {
        database.exec(`UPDATE recordings SET ${column} = ${column} - ${8 * 86400}`);
    }
    database.close();
    const again = await sim.startAgain();
    try {
        // only the ones with a file lose them
        await waitFor(async () => (await getRecordings(again)).some(r => r.size === 0), "the samples are deleted", 80000);
        assert.deepEqual((await getRecordings(again)).map(r => [r.id, r.size > 0, r.file]), [[b.id, true, ""], [d.id, false, "/Recordings/d.dlog"]]);
        assert.deepEqual(getRecordingFolders({ sim }, source), [`${b.id}`]);
        await again.expectError(`SENS:HIST:REC:EXP ${d.id},"/Recordings/export.dlog"`, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        // nothing is left of it without the file
        await again.write('MMEM:DEL "/Recordings/d.dlog"');
        await waitFor(async () => (await getRecordings(again)).length === 1, "the entry is deleted");
    } finally {
        await sim.stop(again);
        again.close();
    }
});

test("recordings: the file after a power cut", { slots, env, simOnly: true, timeout: 120000 }, async bb3 => {
    const sim = bb3.sim;
    await getSource(bb3, 1);
    await setItems(bb3, ["U", 101], ["DIN1", 0]);
    await bb3.write("SENS:DLOG:TIME 100");
    await bb3.write('INIT:DLOG "/Recordings/cut.dlog"');
    await sleep(2000);
    await bb3.write('SENS:DLOG:TRAC:BOOK "before"');
    // until its rows and the bookmark are on the disk
    await sleep(WRITE_PERIOD_MS + 3000);
    const [before] = await getRecordings(bb3);
    await sim.kill();
    bb3.close();
    assert.equal(readRecording(getFile(bb3, "cut.dlog")).rows.length, 0);

    const again = await sim.startAgain();
    try {
        const [recording] = await getRecordings(again);
        assert.deepEqual([recording.id, recording.state, recording.file], [before.id, "INTERRUPTED", "/Recordings/cut.dlog"]);
        const file = readRecording(getFile(bb3, "cut.dlog"));
        assert.ok(file.rows.length * 0.02 > 5, `${file.rows.length} rows`);
        assertNear(file.duration, file.rows.length * 0.02, { rel: 1e-3 });
        assert.deepEqual(file.bookmarks.map(b => b.text), ["before"]);
        assertNear(file.bookmarks[0].row * 0.02, 2, { abs: 1 });

        // a shutdown ends the recording and its file
        await setItems(again, ["U", 101]);
        await again.write("SENS:DLOG:TIME 100");
        await again.write('INIT:DLOG "/Recordings/shutdown.dlog"');
        await sleep(2000);
    } finally {
        await sim.stop(again);
        again.close();
    }
    const file = readRecording(getFile(bb3, "shutdown.dlog"));
    assert.ok(file.rows.length > 50 && file.duration > 1, `${file.rows.length} rows, ${file.duration} s`);
});

test("recordings: a part of the history as a recording", { slots, env, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    await bb3.write(`SENS:HIST:RULE "${source}","slow","u.mon,p.mon","",1,0,0,0,0`);
    await bb3.write('SENS:HIST:RULE "bb3","slow","din","",1,0,0,0,0');
    await sleep(3500);
    // samples of a second, then of 10 ms
    await bb3.write(`SENS:HIST:RULE "${source}","fast","u.mon","",0.01,0,0,0,0`);
    await sleep(4000);
    await bb3.write(`SENS:HIST:RULE:DEL "${source}","fast"`);
    await sleep(3000);
    const to = Math.floor(now()) - 0.5;
    const from = to - 8;
    await bb3.write(`SENS:HIST:REC:SAVE "kept",${from},${to},"${source}","u.mon","${source}","p.mon","bb3","din"`);
    const recording = await waitForState(bb3, "DONE");
    assert.deepEqual([recording.name, recording.columns], ["kept", 3]);
    assertNear(recording.period, 0.01, { rel: 1e-6 });
    assertNear(recording.from, from, { abs: 1e-5 });
    assertNear(recording.to, to, { abs: 1e-5 });

    const history = await getHistory(bb3, source, "u.mon", from, to);
    const samples = await getSamples(bb3, recording.id, source, "u.mon", 0, now());
    assert.ok(samples.filter(p => p.length < 0.1).length > 300);
    const isSlow = p => p.length > 0.9;
    const slow = samples.filter(isSlow);
    assert.ok(slow.length >= 2 && slow.every(p => p.min < 6 && p.max > 14), `${slow.length} slow samples`);
    // the same samples with their minimum and maximum
    assert.equal(samples.length, history.length);
    samples.forEach((sample, i) => {
        assertNear(sample.time, history[i].time, { abs: 1e-3 });
        assert.deepEqual([sample.min, sample.max, sample.avg], [history[i].min, history[i].max, history[i].avg]);
    });
    // where the two rules meet the one that is longer is over the others by at most a half of it
    for (let i = 1; i < samples.length; i++) {
        assert.ok(samples[i].time >= samples[i - 1].time + samples[i - 1].length / 2 - 1e-3, `${i} is over the one before it`);
    }
    // fewer points than samples: the slow samples are as long as before
    for (const points of [40, 100, 300]) {
        const some = await getSamples(bb3, recording.id, source, "u.mon", recording.from, recording.to, points);
        assert.ok(some.length <= points && some.some(p => p.length < 0.5), `${some.length} of ${points}`);
        assert.equal(some.filter(isSlow).length, slow.length);
        assertNear(some.reduce((sum, p) => sum + p.length, 0), samples.reduce((sum, p) => sum + p.length, 0), { abs: 0.6 });
    }
    // the other fields have only the slow rule
    assert.ok((await getSamples(bb3, recording.id, source, "p.mon", 0, now())).length >= 6);
    assert.ok((await getSamples(bb3, recording.id, "bb3", "din", 0, now())).length >= 6);

    // the history starts in the middle of the time
    const [first] = await getHistory(bb3, source, "p.mon", to - 60, to);
    for (let i = 1; i <= 6; i++) {
        await bb3.write(`SENS:HIST:REC:SAVE "${i}",${first.time - i},${first.time + 1.5},"${source}","p.mon"`);
        await waitForState(bb3, "DONE");
        await bb3.write(`SENS:HIST:REC:DEL ${(await getRecordings(bb3))[0].id}`);
    }

    // it stays when the history is deleted
    await bb3.write(`SENS:HIST:DEL 0,${Math.floor(now())},""`);
    assert.deepEqual(await getSamples(bb3, recording.id, source, "u.mon", 0, now()), samples);
    const dlog = await exportRecording(bb3, recording.id);
    assertNear(dlog.rows.length, 800, { abs: 1 });
});

test("recordings: other rules, a module reload", { slots, env, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    await setItems(bb3, ["U", 101]);
    await bb3.write("SENS:DLOG:PER 0.001");
    await bb3.write("SENS:DLOG:TIME 100");
    await bb3.write("INIT:DLOG");
    await waitFor(async () => (await getRecordings(bb3))[0].from > 0, "the start");
    await sleep(1000);
    // a rule and the YT rate don't change the stream
    await bb3.write(`SENS:HIST:RULE "${source}","fast","u.mon","",0.0001,0,0,0,0`);
    await sleep(1000);
    await bb3.write(`SENS:HIST:RULE:DEL "${source}","fast"`);
    await sleep(1500);
    const [{ id, from }] = await getRecordings(bb3);
    const to = now() - 1.5;
    const points = await getSamples(bb3, id, source, "u.mon", from, to, 100);
    assertNear(points.reduce((sum, p) => sum + p.valid, 0), to - from, { abs: 0.03 });

    await bb3.write("DEBU:MOD:REL 1");
    const again = now();
    await waitFor(async () => (await getSamples(bb3, id, source, "u.mon", again, now(), 10)).length > 0, "it goes on");
    await sleep(1000);
    await bb3.write("ABOR:DLOG");
    const [recording] = await getRecordings(bb3);
    assert.deepEqual([recording.id, recording.state], [id, "DONE"]);
});

test("recordings: after a power cut, then without the database", { slots, env, simOnly: true, timeout: 120000 }, async bb3 => {
    const sim = bb3.sim;
    const folder = path.join(sim.stateDir, "history");
    const source = await getSource(bb3, 1);
    await setItems(bb3, ["U", 101]);
    await bb3.write('SENS:DLOG:NAME "cut"');
    await bb3.write("SENS:DLOG:TIME 100");
    await bb3.write("INIT:DLOG");
    // until its samples are on the disk
    await sleep(WRITE_PERIOD_MS + 3000);
    const [before] = await getRecordings(bb3);
    await sim.kill();
    bb3.close();

    let again = await sim.startAgain();
    let samples;
    try {
        await getSource(again, 1);
        const [recording] = await getRecordings(again);
        assert.deepEqual([recording.id, recording.name, recording.state, recording.from], [before.id, "cut", "INTERRUPTED", before.from]);
        assert.ok(recording.to > recording.from + 5 && recording.to <= before.to + 1, `${recording.to - recording.from} s`);
        samples = await getSamples(again, before.id, source, "u.mon", 0, now());
        assertNear(samples.length, (recording.to - recording.from) / 0.02, { abs: 1 });
        // an armed one is gone after a power cut
        await setItems(again, ["U", 101]);
        await again.write("TRIG:DLOG:SOUR BUS");
        await again.write("INIT:DLOG");
        assert.equal((await getRecordings(again)).length, 2);
    } finally {
        await sim.kill();
        again.close();
    }

    again = await sim.startAgain();
    try {
        assert.deepEqual((await getRecordings(again)).map(r => r.state), ["INTERRUPTED"]);
    } finally {
        await sim.stop(again);
        again.close();
    }

    // no database: the recording comes from its files
    for (const name of fs.readdirSync(folder).filter(name => name.startsWith("history.db"))) {
        fs.rmSync(path.join(folder, name));
    }
    again = await sim.startAgain();
    try {
        await getSource(again, 1);
        const [recording, ...others] = await getRecordings(again);
        assert.deepEqual([others.length, recording.id, recording.state, recording.columns, recording.period], [0, before.id, "DONE", 1, 0.02]);
        assertNear(recording.from, before.from, { abs: 1e-3 });
        assert.deepEqual(await getSamples(again, before.id, source, "u.mon", 0, now()), samples);
        assert.deepEqual((await getFields(again, before.id)).map(f => f.field), ["u.mon"]);
        // the next one has another id; a shutdown ends it
        await setItems(again, ["U", 101]);
        await again.write("SENS:DLOG:TIME 100");
        await again.write("INIT:DLOG");
        await waitFor(async () => (await getRecordings(again))[0].from > 0, "the start");
        await sleep(1000);
    } finally {
        await sim.stop(again);
        again.close();
    }
    again = await sim.startAgain();
    try {
        const recordings = await getRecordings(again);
        assert.deepEqual(recordings.map(r => r.state), ["DONE", "DONE"]);
        assert.ok(recordings[0].id > before.id && recordings[0].to > recordings[0].from + 0.9);
    } finally {
        await sim.stop(again);
        again.close();
    }
});
