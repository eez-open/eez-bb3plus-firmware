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

// The field history (src/bb3/history/history.h): the samples the rules record
// and the events around them, over SENSe:HISTory, after a restart, a power cut
// and with a damaged database.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { DATA_TYPE_BIT, readRecording } from "../lib/dlog.mjs";
import { PushClient, parseHistoryData } from "../lib/push.mjs";

const SCPI_ERROR_EXECUTION_ERROR = -200;
const SCPI_ERROR_DATA_OUT_OF_RANGE = -222;
const SCPI_ERROR_TOO_MUCH_DATA = -223;
const SCPI_ERROR_ILLEGAL_PARAMETER_VALUE = -224;
const SCPI_ERROR_MASS_STORAGE_ERROR = -250;
const SCPI_ERROR_PUSH_PORT_ONLY = 773;

const FRAME_HISTORY_DATA = 11;

// chunk_file.h, detail_file.h
const CHUNK_FIELD = 2;
const CHUNK_DETAIL = 4;
const DETAIL_FLAG_CONTINUES = 1;
const DETAIL_FLAG_COMPLETE = 2;
const DETAIL_FLAG_RANGES = 4;

// the samples are written to the disk every 10 s
const WRITE_PERIOD_MS = 10000;

const now = () => Date.now() / 1000;

// the values of an answer, the quoted ones as strings, the others as numbers
function parse(answer) {
    return [...answer.matchAll(/"((?:[^"]|"")*)"|([^,]+)/g)].map(([, text, number]) =>
        text !== undefined ? text.replaceAll('""', '"') : parseFloat(number)
    );
}

function rows(values, names) {
    const result = [];
    for (let i = 0; i + names.length <= values.length; i += names.length) {
        result.push(Object.fromEntries(names.map((name, j) => [name, values[i + j]])));
    }
    return result;
}

async function getCatalog(bb3) {
    return rows(parse(await bb3.query("SENS:HIST:CAT?")), ["source", "field", "label", "color", "channel", "unit", "bits", "first", "last"]);
}

async function getData(bb3, source, field, from, to, points = 1000) {
    const [count, ...values] = parse(await bb3.query(`SENS:HIST:DATA? "${source}","${field}",${from},${to},${points}`));
    const data = rows(values, ["time", "length", "min", "max", "avg", "valid"]);
    assert.equal(data.length, count);
    return data;
}

async function getEvents(bb3, args = `0,${now() + 10},1000`) {
    const [count, ...values] = parse(await bb3.query(`SENS:HIST:EVEN? ${args}`));
    const events = rows(values, ["time", "type", "source", "slot", "channel", "field", "value", "text"]);
    assert.equal(events.length, count);
    return events;
}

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
    const event = await waitFor(async () => (await getEvents(bb3)).findLast(e => e.type === "MODULE_STARTED" && e.slot === slot), `module ${slot}`);
    assert.ok(event.source, "the source of the event");
    return event.source;
}

// samples of the period, each follows the one before
function checkContinuous(data, period) {
    assert.ok(data.length >= 3, `${data.length} samples`);
    for (const [i, sample] of data.entries()) {
        assertNear(sample.length, period, { rel: 0.001 });
        assertNear(sample.valid, period, { rel: 0.02 });
        assert.ok(i === 0 || Math.abs(sample.time - data[i - 1].time - period) < 0.02, `${sample.time - data[i - 1]?.time}`);
    }
}

// records the fields all the time
async function recordAlways(bb3, source, fields = "u.mon", period = 0.1) {
    await bb3.write(`SENS:HIST:RULE "${source}","always","${fields}","",${period},0,0,0,0`);
}

test("history: the catalog, the samples and the events", { slots: { 1: "dcp405plus", 2: "dcp405plus", 4: "mio168plus" }, simOnly: true }, async bb3 => {
    const start = now();
    const sources = [await getSource(bb3, 1), await getSource(bb3, 2), await getSource(bb3, 4)];
    assert.equal(new Set(sources).size, 3);

    const catalog = await getCatalog(bb3);
    assert.deepEqual(catalog.filter(f => f.source === "bb3").map(f => [f.field, f.label, f.channel, f.bits]), [["din", "DIN", 1, 3]]);
    for (const source of sources.slice(0, 2)) {
        assert.deepEqual(catalog.filter(f => f.source === source).map(f => [f.field, f.label, f.channel, f.unit, f.bits]), [
            ["u.mon", "U", 1, "V", 0],
            ["i.mon", "I", 1, "A", 0],
            ["p.mon", "P", 1, "W", 0],
        ]);
    }
    assert.equal(catalog.filter(f => f.source === sources[2]).length, 5);

    // without a rule nothing is recorded
    await deleteRules(bb3, sources[1]);
    await deleteRules(bb3, sources[0]);
    await recordAlways(bb3, sources[0]);
    await recordAlways(bb3, "bb3", "din");
    await sleep(1500);
    // the output of the first module on, then off
    await bb3.write("INST:SEL CH1");
    await bb3.write("CURR 1");
    await bb3.write("VOLT 5");
    await bb3.write("OUTP ON,(@101)");
    await bb3.write('SENS:HIST:BOOK "say ""hello""",(@101)');
    await sleep(4000);
    await bb3.write("OUTP OFF,(@101)");
    await bb3.write('SENS:HIST:BOOK "all"');
    // the inputs of BB3+
    await bb3.write("SIMU:PIN1 ON");
    await sleep(2500);

    const events = await waitFor(async () => {
        const list = await getEvents(bb3);
        return list.some(e => e.type === "OUTPUT_OFF") && list;
    }, "OUTPUT_OFF");
    assert.equal(events[0].type, "STARTED");
    assert.equal(events[0].text, "");
    const on = events.find(e => e.type === "OUTPUT_ON");
    const off = events.find(e => e.type === "OUTPUT_OFF");
    for (const event of [on, off]) {
        assert.deepEqual([event.source, event.slot, event.channel], [sources[0], 1, 1]);
    }
    assertNear(off.time - on.time, 4, { abs: 0.5 });
    const bookmarks = events.filter(e => e.type === "BOOKMARK").map(e => [e.source, e.slot, e.channel, e.text]);
    assert.deepEqual(bookmarks, [[sources[0], 1, 1, 'say "hello"'], ["bb3", 0, 0, "all"]]);

    const data = await getData(bb3, sources[0], "u.mon", start - 60, now());
    checkContinuous(data, 0.1);
    const full = data.filter(r => r.time > on.time + 0.5 && r.time + r.length < off.time - 0.2);
    assert.ok(full.length >= 25, `${full.length} samples with the output on`);
    for (const record of full) {
        assertNear(record.avg, 5, { abs: 0.05 });
    }
    assert.deepEqual(await getData(bb3, sources[1], "u.mon", start - 60, now()), []);
    const times = (await getCatalog(bb3)).filter(f => f.field === "u.mon").map(f => [f.first, f.last]);
    // whole seconds
    assert.equal(times[0][0], Math.floor(data[0].time));
    assertNear(times[0][1], now(), { abs: 1.5 });
    assert.deepEqual(times[1], [0, 0]);

    // DIN1: 0, then 1
    const din = await getData(bb3, "bb3", "din", start - 60, now());
    checkContinuous(din, 0.1);
    assert.deepEqual([din[0].min, din[0].max, din.at(-1).min, din.at(-1).max], [0, 0, 1, 1]);
    assert.ok(Number.isNaN(din[0].avg));

    // fewer points: longer ones, with the same minimum, maximum and time
    const few = await getData(bb3, sources[0], "u.mon", start - 60, now(), 3);
    assert.ok(few.length <= 3 && few.every(r => r.length > 0.1));
    assertNear(Math.max(...few.map(r => r.max)), Math.max(...data.map(r => r.max)), { abs: 1e-3 });
    assert.ok(few.reduce((sum, r) => sum + r.valid, 0) >= data.reduce((sum, r) => sum + r.valid, 0) - 0.01);

    // the pages of the events
    assert.deepEqual(await getEvents(bb3, `0,${now() + 10},2,1`), events.slice(1, 3));
    assert.deepEqual(await getEvents(bb3, "0,1000"), []);
    // the newest first, only before the time
    // (between two of the times, which are rounded to 1 ms)
    const before = on.time - 0.0055;
    const newestFirst = await getEvents(bb3, `${before},0,1000`);
    assert.deepEqual(newestFirst.toReversed(), events.filter(e => e.time < before));
});

test("history: the errors of the commands", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    await bb3.expectError('SENS:HIST:DATA? "nope","u.mon",0,1', SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    await bb3.expectError(`SENS:HIST:DATA? "${source}","nope",0,1`, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    await bb3.expectError(`SENS:HIST:DATA? "${source}","u.mon",2,1`, SCPI_ERROR_DATA_OUT_OF_RANGE);
    await bb3.expectError(`SENS:HIST:DATA? "${source}","u.mon",0,1,0`, SCPI_ERROR_DATA_OUT_OF_RANGE);
    await bb3.expectError(`SENS:HIST:DATA? "${source}","u.mon",0,1,10001`, SCPI_ERROR_DATA_OUT_OF_RANGE);
    await bb3.expectError("SENS:HIST:EVEN? 0,1,1001", SCPI_ERROR_DATA_OUT_OF_RANGE);
    await bb3.expectError(`SENS:HIST:BOOK "${"x".repeat(201)}"`, -144);
    assert.deepEqual(await getData(bb3, source, "u.mon", 0, 1), []);
});

test("history: a protection trip", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    await getSource(bb3, 1);
    await bb3.write("INST:SEL CH1");
    await bb3.write("SIMU:LOAD 1");
    await bb3.write("CURR:PROT:DEL MIN");
    await bb3.write("CURR:PROT:STAT ON");
    await bb3.write("VOLT 5");
    await bb3.write("CURR 1");
    await bb3.write("OUTP ON,(@101)");
    await waitFor(async () => (await getEvents(bb3)).some(e => e.type === "OUTPUT_OFF"), "OUTPUT_OFF");
    await sleep(300);
    const events = (await getEvents(bb3)).filter(e => ["OUTPUT_ON", "OUTPUT_OFF", "TRIP"].includes(e.type));
    assert.deepEqual(events.map(e => [e.type, e.slot, e.channel, e.text]), [
        ["OUTPUT_ON", 1, 1, ""],
        ["TRIP", 1, 1, "OCP"],
        ["OUTPUT_OFF", 1, 1, ""],
    ]);
    assert.ok((await getEvents(bb3)).some(e => e.type === "ERROR" && /OCP/.test(e.text)), "the message of the module");
});

test("history: goes on after a shutdown", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const sim = bb3.sim;
    const source = await getSource(bb3, 1);
    await deleteRules(bb3, source);
    await recordAlways(bb3, source);
    await sleep(4500);
    const before = await getData(bb3, source, "u.mon", now() - 60, now());
    assert.ok(before.length >= 30);
    await bb3.write('SENS:HIST:BOOK "before"');
    await sim.stop(bb3);
    bb3.close();

    const again = await sim.startAgain();
    try {
        assert.equal(await getSource(again, 1), source);
        // nothing is lost, also the samples not written before the shutdown
        const after = await getData(again, source, "u.mon", now() - 60, now());
        // (the time of samples that are not written yet gets more exact with the ones after them)
        for (const [i, sample] of before.entries()) {
            assertNear(after[i].time, sample.time, { abs: 1e-3 });
            assert.deepEqual([after[i].min, after[i].max, after[i].avg], [sample.min, sample.max, sample.avg]);
        }
        const types = (await getEvents(again)).map(e => [e.type, e.text]);
        const stopped = types.findIndex(([type]) => type === "STOPPED");
        assert.deepEqual(types.slice(stopped - 1 < 0 ? 0 : stopped, stopped + 2), [["STOPPED", ""], ["STARTED", ""]]);
        assert.ok(types.some(([type, text]) => type === "BOOKMARK" && text === "before"));
        // the time without BB3+ in a longer point is not valid time
        const data = await getData(again, source, "u.mon", now() - 3600, now(), 2);
        const valid = data.reduce((sum, r) => sum + r.valid, 0);
        assert.ok(valid >= before.length * 0.1 - 1e-3 && valid <= now() - before[0].time, `${valid} s`);
    } finally {
        await sim.stop(again);
        again.close();
    }
});

test("history: after a power cut, then with a damaged database", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const sim = bb3.sim;
    const folder = path.join(sim.stateDir, "history");
    const source = await getSource(bb3, 1);
    await deleteRules(bb3, source);
    await recordAlways(bb3, source);
    await bb3.write('SENS:HIST:BOOK "kept"');
    // until the first samples are on the disk
    const [name] = await waitFor(() => {
        const files = getDetailFiles(sim, source, "always");
        return files.length > 0 && files;
    }, "the file of the samples", WRITE_PERIOD_MS + 5000);
    await sleep(500);
    await sim.kill();
    bb3.close();

    // the last chunk was not completely written
    const file = path.join(folder, "samples", source, "detail", "always", name);
    const size = fs.statSync(file).size;
    fs.appendFileSync(file, fs.readFileSync(file).subarray(size - 60, size - 20));

    let again = await sim.startAgain();
    let records;
    try {
        assert.equal(await getSource(again, 1), source);
        records = await getData(again, source, "u.mon", now() - 60, now());
        assert.ok(records.length >= 50, `${records.length} samples`);
        const events = await getEvents(again);
        assert.ok(events.some(e => e.type === "BOOKMARK" && e.text === "kept"));
        const started = events.filter(e => e.type === "STARTED").map(e => e.text);
        assert.deepEqual(started, ["", "not shut down before"]);
        assert.ok(!events.some(e => e.type === "STOPPED"));
        const minutes = await getData(again, source, "u.mon", now() - 600, now(), 11);
        assert.ok(minutes.reduce((sum, r) => sum + r.valid, 0) >= records.length * 0.1 - 0.3);
    } finally {
        await sim.kill();
        again.close();
    }

    // no database: the sources and the fields come from the files
    for (const name of fs.readdirSync(folder).filter(name => name.startsWith("history.db"))) {
        fs.rmSync(path.join(folder, name));
    }
    fs.writeFileSync(path.join(folder, "history.db"), "not a database".repeat(1000));
    again = await sim.startAgain();
    try {
        assert.equal(await getSource(again, 1), source);
        const field = (await getCatalog(again)).find(f => f.source === source && f.field === "u.mon");
        assert.equal(field.first, Math.floor(records[0].time));
        const after = await getData(again, source, "u.mon", records[0].time - 0.01, now());
        assert.deepEqual(after[0], records[0]);
        assert.ok(fs.existsSync(path.join(folder, "history.db.damaged")));
    } finally {
        await sim.stop(again);
        again.close();
    }
});

test("history: off when the database can't be opened", {
    slots: { 1: "dcp405plus" },
    simOnly: true,
    beforeStart: stateDir => fs.mkdirSync(path.join(stateDir, "history", "history.db"), { recursive: true }),
}, async bb3 => {
    await bb3.expectError("SENS:HIST:CAT?", SCPI_ERROR_MASS_STORAGE_ERROR);
    await bb3.expectError('SENS:HIST:BOOK "x"', SCPI_ERROR_MASS_STORAGE_ERROR);
    await bb3.write("INST:SEL CH1");
    await bb3.write("OUTP ON,(@101)");
});

////////////////////////////////////////////////////////////////////////////////
// The detail

async function getRules(bb3, source) {
    const [count, ...values] = parse(await bb3.query(`SENS:HIST:RULE? "${source}"`));
    const rules = rows(values, ["name", "fields", "condition", "period", "before", "after", "keep", "size"]);
    assert.equal(rules.length, count);
    return rules;
}

async function getLimits(bb3) {
    const [maxSize, minFree, size, free, diskSize] = parse(await bb3.query("SENS:HIST:LIM?"));
    return { maxSize, minFree, size, free, diskSize };
}

// also the ones the module gives
async function deleteRules(bb3, source) {
    for (const { name } of await getRules(bb3, source)) {
        await bb3.write(`SENS:HIST:RULE:DEL "${source}","${name}"`);
    }
}

function getDetailFiles(sim, source, rule) {
    const folder = path.join(sim.stateDir, "history", "samples", source, "detail", rule);
    return fs.existsSync(folder) ? fs.readdirSync(folder).sort() : [];
}

// The parts without a gap of each field, from the flags of the chunks (detail_file.h).
function getDetailRuns(sim, source, rule) {
    const folder = path.join(sim.stateDir, "history", "samples", source, "detail", rule);
    const runs = {};
    for (const name of getDetailFiles(sim, source, rule)) {
        const data = fs.readFileSync(path.join(folder, name));
        const fields = [];
        for (let p = 24; p + 24 <= data.length; ) {
            const type = data.readUInt16LE(p + 4);
            const field = data.readUInt16LE(p + 6);
            const time = Number(data.readBigInt64LE(p + 16)) / 1e6;
            const payload = p + 24;
            p = payload + data.readUInt32LE(p + 8);
            if (type === CHUNK_FIELD) {
                fields.push(data.toString("latin1", payload + 4, data.indexOf(0, payload + 4)));
            } else if (type === CHUNK_DETAIL && p <= data.length) {
                const period = data.readDoubleLE(payload);
                const count = data.readUInt32LE(payload + 8);
                const flags = data.readUInt16LE(payload + 12);
                const list = (runs[fields[field]] ??= []);
                if (!(flags & DETAIL_FLAG_CONTINUES)) {
                    list.push({ time, period, count: 0, chunks: 0, files: new Set(), complete: true, ranges: true });
                }
                const run = list.at(-1);
                run.count += count;
                run.chunks++;
                run.files.add(name);
                run.complete &&= (flags & DETAIL_FLAG_COMPLETE) !== 0;
                run.ranges &&= (flags & DETAIL_FLAG_RANGES) !== 0;
                run.end = time + count * period;
            }
        }
    }
    return runs;
}

async function setOutput(bb3, on) {
    await bb3.write(`OUTP ${on ? "ON" : "OFF"},(@101)`);
}

test("history: the detail while the output is on, with the time before and after", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    await bb3.write("INST:SEL CH1");
    await bb3.write("CURR 1");
    await bb3.write("VOLT 5");
    await deleteRules(bb3, source);
    await bb3.write(`SENS:HIST:RULE "${source}","on","u.mon,i.mon","output_enable = 1",0.01,1,0.5,0,0`);
    assert.deepEqual(await getRules(bb3, source), [
        { name: "on", fields: "u.mon,i.mon", condition: "output_enable = 1", period: 0.01, before: 1, after: 0.5, keep: 0, size: 0 },
    ]);
    await sleep(3500);
    await setOutput(bb3, true);
    await sleep(3000);
    await setOutput(bb3, false);
    const events = await waitFor(async () => {
        const list = await getEvents(bb3);
        return list.some(e => e.type === "DETAIL_STOPPED") && list;
    }, "DETAIL_STOPPED");
    await sleep(1500);

    const on = events.find(e => e.type === "OUTPUT_ON").time;
    const off = events.find(e => e.type === "OUTPUT_OFF").time;
    const started = events.filter(e => e.type.startsWith("DETAIL_"));
    assert.deepEqual(started.map(e => [e.type, e.source, e.slot, e.text]), [
        ["DETAIL_STARTED", source, 1, "on"],
        ["DETAIL_STOPPED", source, 1, "on"],
    ]);
    // the time before and after is a part of it
    assertNear(started[0].time, on - 1, { abs: 0.2 });
    assertNear(started[1].time, off + 0.5, { abs: 0.2 });

    for (const field of ["u.mon", "i.mon"]) {
        const samples = await getData(bb3, source, field, on - 3, off + 3, 5000);
        assertNear(samples[0].time, on - 1, { abs: 0.4 });
        assertNear(samples.at(-1).time, off + 0.5, { abs: 0.4 });
        assertNear(samples.length, (samples.at(-1).time - samples[0].time) / 0.01 + 1, { abs: 3 });
        for (const [i, sample] of samples.entries()) {
            assertNear(sample.length, 0.01, { abs: 1e-4 });
            assert.ok(i === 0 || Math.abs(sample.time - samples[i - 1].time - 0.01) < 0.021, `${sample.time - samples[i - 1]?.time}`);
        }
    }

    const all = await getData(bb3, source, "u.mon", on - 3, off + 3, 5000);
    const steady = all.filter(p => p.time > on + 0.7 && p.time < off - 0.3);
    assert.ok(steady.length > 100);
    for (const sample of steady) {
        assertNear(sample.avg, 5, { abs: 0.05 });
    }

    // points longer than the samples
    const points = await getData(bb3, source, "u.mon", on + 1, on + 2, 10);
    assert.equal(points.length, 10);
    assert.ok(points.every(p => Math.abs(p.length - 0.1) < 1e-6 && Math.abs(p.valid - 0.1) < 0.015 && Math.abs(p.avg - 5) < 0.05));

    // no more after the rule is deleted, what it has stays
    await bb3.write(`SENS:HIST:RULE:DEL "${source}","on"`);
    assert.deepEqual(await getRules(bb3, source), []);
    const time = now();
    await setOutput(bb3, true);
    await sleep(2500);
    assert.deepEqual(await getData(bb3, source, "u.mon", time, now(), 5000), []);
    assert.ok((await getData(bb3, source, "u.mon", on, off, 5000)).length > 250);
});

test("history: the newest samples can be read many times a second", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 5");
    await deleteRules(bb3, source);
    await bb3.write(`SENS:HIST:RULE "${source}","on","u.mon,i.mon","output_enable = 1",0.01,0,0,0,0`);
    await setOutput(bb3, true);
    await waitFor(async () => {
        const samples = await getData(bb3, source, "u.mon", now() - 1, now());
        return samples.length > 80;
    }, "a second of samples");
    await sleep(2000);

    const second = Math.floor(now()) - 1;
    for (const start of [0.002, 0.005, 0.008]) {
        const samples = await getData(bb3, source, "u.mon", second - start, second + 0.5);
        assert.ok(samples.length >= 49, `${start}: ${samples.length}`);
    }

    // over more than one write to the disk, the second half with a recording of the same field too
    const start = now();
    let numReads = 0;
    for (const end = Date.now() + 2 * WRITE_PERIOD_MS + 2000; Date.now() < end; numReads++) {
        if (numReads === 120) {
            await bb3.write('SENS:DLOG:CLE');
            await bb3.write('SENS:DLOG:ITEM1 "U",(@101)');
            await bb3.write("SENS:DLOG:PER 0.02");
            await bb3.write("INIT:DLOG");
        }
        const time = now();
        const samples = await getData(bb3, source, "u.mon", time - 1, time);
        // they are here at once, none is missing or there twice
        assertNear(samples.at(-1).time, time, { abs: 0.5 });
        for (let i = 1; i < samples.length; i++) {
            assertNear(samples[i].time - samples[i - 1].time, 0.01, { abs: 0.006 });
        }
        await sleep(80);
    }
    assert.ok(numReads > 150, `${numReads} reads`);
    await bb3.write("ABOR:DLOG");
    await setOutput(bb3, false);
    await sleep(1000);

    // the reads didn't split what is written
    const runs = getDetailRuns(bb3.sim, source, "on")["u.mon"];
    const numChunks = runs.reduce((count, run) => count + run.chunks, 0);
    assert.ok(numChunks <= (now() - start) * 1000 / WRITE_PERIOD_MS + 3, `${numChunks} chunks`);
    assert.deepEqual(await bb3.errors(), []);
});

test("history: more rules record the same field", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    await bb3.write("INST:SEL CH1");
    await bb3.write("SIMU:LOAD 10");
    await bb3.write("CURR 2");
    await bb3.write("VOLT 1");
    await deleteRules(bb3, source);
    await bb3.write(`SENS:HIST:RULE "${source}","all","u.mon,i.mon","",0.1,0,0,0,0`);
    await bb3.write(`SENS:HIST:RULE "${source}","high","u.mon","i.mon > 0.5 OFF 0.3",0,0.2,0,0,0`);
    await setOutput(bb3, true);
    await sleep(3000);
    const high = now();
    await bb3.write("VOLT 8");
    await sleep(1500);
    // between the two levels
    await bb3.write("VOLT 4");
    await sleep(1500);
    const low = now();
    await bb3.write("VOLT 1");
    const isHigh = e => e.type.startsWith("DETAIL_") && e.text === "high";
    await waitFor(async () => (await getEvents(bb3)).some(e => isHigh(e) && e.type === "DETAIL_STOPPED"), "DETAIL_STOPPED");

    // the samples of the faster rule where it has them, of the slower one before and after it
    const all = await getData(bb3, source, "u.mon", high - 2, low + 2, 10000);
    const voltage = all.filter(p => p.length < 0.01);
    const slow = all.filter(p => p.length > 0.01);
    assert.ok(slow.length >= 25 && slow.every(p => Math.abs(p.length - 0.1) < 1e-3), `${slow.length} samples`);
    assert.ok(slow.every(p => p.time + p.length < voltage[0].time + 0.11 || p.time > voltage.at(-1).time - 0.11));
    assertNear(voltage[0].time, high - 0.2, { abs: 0.3 });
    assertNear(voltage.at(-1).time, low, { abs: 0.4 });
    assert.ok(voltage[0].length <= 0.0011, `the period ${voltage[0].length}`);
    assertNear(voltage.length, (voltage.at(-1).time - voltage[0].time) / voltage[0].length, { rel: 0.03 });
    // the slower rule recorded it all the time
    const runs = await waitFor(() => {
        const files = getDetailRuns(bb3.sim, source, "all");
        return files["u.mon"]?.at(-1).end > low && files;
    }, "the file of the slower rule", WRITE_PERIOD_MS + 3000);
    for (const field of ["u.mon", "i.mon"]) {
        assert.equal(runs[field].length, 1);
        assertNear(runs[field][0].count * 0.1, runs[field][0].end - runs[field][0].time, { abs: 0.01 });
        assert.ok(runs[field][0].time < high - 2 && runs[field][0].ranges);
    }
    assert.ok(getDetailRuns(bb3.sim, source, "high")["u.mon"].every(run => !run.ranges));
    const current = await getData(bb3, source, "i.mon", high - 1, low + 1, 10000);
    assertNear(current[0].length, 0.1, { abs: 1e-3 });
    assertNear(current.length, (low - high + 2) / 0.1, { abs: 3 });
    assert.deepEqual((await getEvents(bb3)).filter(isHigh).map(e => e.type), ["DETAIL_STARTED", "DETAIL_STOPPED"]);
});

test("history: a short pulse is in the minimum and the maximum of a slow rule", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    await deleteRules(bb3, source);
    await recordAlways(bb3, source, "u.mon", 1);
    await bb3.write("INST:SEL CH1");
    await bb3.write("CURR 1");
    await bb3.write("VOLT 5");
    await setOutput(bb3, true);
    await sleep(4000);
    // for some ms
    const time = now();
    await bb3.write("VOLT 12");
    await bb3.write("VOLT 5");
    await sleep(3500);

    const check = async data => {
        const pulse = data.filter(p => p.max > 8);
        assert.ok(pulse.length >= 1 && pulse.length <= 2, JSON.stringify(data));
        assert.ok(pulse[0].time <= time + 0.1 && pulse.at(-1).time + pulse.at(-1).length >= time);
        assert.ok(pulse.every(p => p.avg < 7 && p.min > 4 && p.min < 5.5), JSON.stringify(pulse));
    };
    const samples = await getData(bb3, source, "u.mon", time - 3, time + 3);
    assert.ok(samples.length >= 4 && samples.every(p => Math.abs(p.length - 1) < 1e-3));
    await check(samples);
    await check(await getData(bb3, source, "u.mon", time - 100, time + 100, 40));
    const [sample] = rows(parse(await bb3.query(`SENS:HIST:SAMP? "${source}","u.mon",${time + 0.02}`)).slice(1), ["time", "length", "min", "max", "avg", "valid"]);
    assertNear(sample.length, 1, { abs: 1e-3 });
    // the measured maximum too
    const statistics = parse(await bb3.query(`SENS:HIST:STAT? "${source}","u.mon",${time - 3},${time + 3}`));
    assert.equal(statistics[2], Math.max(...samples.map(p => p.max)));
});

test("history: the values of each second of an older BB3+ are deleted at the start", {
    slots: { 1: "dcp405plus" },
    simOnly: true,
    beforeStart: stateDir => {
        const folder = path.join(stateDir, "history", "samples", "OLD-1", "summary");
        fs.mkdirSync(folder, { recursive: true });
        fs.writeFileSync(path.join(folder, "20261222.1s"), "x");
    },
}, async bb3 => {
    await getSource(bb3, 1);
    assert.ok(!fs.existsSync(path.join(bb3.sim.stateDir, "history", "samples", "OLD-1", "summary")));
});

test("history: the detail of the inputs of BB3+", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    await getSource(bb3, 1);
    await bb3.write('SENS:HIST:RULE "bb3","input","din","din#1 = 1",0,0.1,0.1,0,0');
    await sleep(2500);
    await bb3.write("SIMU:PIN1 ON");
    await sleep(1000);
    await bb3.write("SIMU:PIN1 OFF");
    await sleep(1500);
    const samples = await getData(bb3, "bb3", "din", now() - 5, now(), 10000);
    const ones = samples.filter(p => p.min & 1);
    assertNear(ones.at(-1).time - ones[0].time, 1, { abs: 0.3 });
    assertNear(ones[0].time - samples[0].time, 0.1, { abs: 0.05 });
    assertNear(samples.at(-1).time - ones.at(-1).time, 0.1, { abs: 0.05 });
});

test("history: the errors of the detail commands", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    const rule = (s, name, fields, condition, period = 0.1) => `SENS:HIST:RULE "${s}","${name}","${fields}","${condition}",${period},0,0,0,0`;
    for (const command of [
        rule("nope", "a", "u.mon", ""),
        rule(source, "a/b", "u.mon", ""),
        rule(source, "", "u.mon", ""),
        rule(source, "a", "", ""),
        rule(source, "a", "nope", ""),
        rule(source, "a", "u.mon", "u.mon >"),
        rule(source, "a", "u.mon", "nope > 1"),
        rule(source, "a", "u.mon", "u.mon > 1 AND i.mon > 1 OR i.mon < 0"),
        `SENS:HIST:RULE:DEL "${source}","a"`,
        "SENS:HIST:PROT:DEL 1,2",
        'SENS:HIST:DEL 1,2,"nope"',
    ]) {
        await bb3.expectError(command, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    }
    for (const command of [rule(source, "a", "u.mon", "", 1.5), rule(source, "a", "u.mon", "", -1), "SENS:HIST:LIM 101,10", 'SENS:HIST:DEL 2,1,""']) {
        await bb3.expectError(command, SCPI_ERROR_DATA_OUT_OF_RANGE);
    }
    assert.deepEqual((await getRules(bb3, source)).map(r => r.name), ["output"]);
    await bb3.expectError(`SENS:HIST:INT? "${source}","nope",0,1`, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    await bb3.expectError('SENS:HIST:INT? "bb3","din",0,1', SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    await bb3.expectError('SENS:HIST:RULE:DEF "nope"', SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
});

test("history: protected ranges and deleting", { slots: { 1: "dcp405plus", 2: "dcp405plus" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    const other = await getSource(bb3, 2);
    await bb3.write(`SENS:HIST:RULE "${source}","all","u.mon","",0.01,0,0,0,0`);
    await recordAlways(bb3, other);
    await sleep(3000);
    await bb3.write('SENS:HIST:BOOK "gone",(@101)');
    await sleep(4000);
    await bb3.write('SENS:HIST:BOOK "stays",(@101)');
    const end = now();
    const time = Math.floor(end) - 3;
    const range = [time - 60, time];

    await bb3.write(`SENS:HIST:PROT ${time - 2},${time + 1},"test ""1"""`);
    assert.deepEqual(parse(await bb3.query("SENS:HIST:PROT?")), [1, time - 2, time + 1, 'test "1"']);
    const before = await getData(bb3, source, "u.mon", time - 60, end);
    await bb3.expectError(`SENS:HIST:DEL ${range},"${source}"`, SCPI_ERROR_EXECUTION_ERROR);
    // (the time of samples that are not written yet gets more exact with the ones after them, and the last ones before
    // the end can come only now)
    const again = await getData(bb3, source, "u.mon", time - 60, end);
    assert.ok(again.length >= before.length);
    for (const [i, point] of before.slice(0, -1).entries()) {
        for (const [name, value] of Object.entries(point)) {
            assertNear(again[i][name], value, { abs: ["time", "length", "valid"].includes(name) ? 1e-3 : 0 });
        }
    }
    await bb3.write(`SENS:HIST:PROT:DEL ${time - 2},${time + 1}`);
    assert.equal(await bb3.query("SENS:HIST:PROT?"), "0");

    // the samples next to the range stay
    const isInRange = p => p.time > time - 2.6 && p.time < time - 2.1;
    await bb3.write(`SENS:HIST:DEL ${time - 2.6},${time - 2.1},"${source}"`);
    const left = await getData(bb3, source, "u.mon", time - 3, time, 5000);
    assertNear(left.length, 250, { abs: 4 });
    assert.ok(!left.some(isInRange));

    const count = (await getData(bb3, other, "u.mon", time - 60, time)).length;
    assert.ok(count >= 3);
    await bb3.write(`SENS:HIST:DEL ${range},"${source}"`);
    assert.deepEqual(await getData(bb3, source, "u.mon", ...range, 5000), []);
    assert.equal((await getData(bb3, other, "u.mon", time - 60, time)).length, count);
    const field = (await getCatalog(bb3)).find(f => f.source === source && f.field === "u.mon");
    assert.ok(field.first === time || field.first === time - 1);
    const bookmarks = (await getEvents(bb3)).filter(e => e.type === "BOOKMARK").map(e => e.text);
    assert.deepEqual(bookmarks, ["stays"]);

    // it goes on, nothing is there twice
    await sleep(2500);
    const after = await getData(bb3, source, "u.mon", time, now(), 300);
    assert.ok(after.length > 3);
    // (a point has whole samples of 0.01 s)
    assert.ok(after.every(p => p.valid <= p.length + 0.0101), "the valid time");
    assert.ok((await getData(bb3, source, "u.mon", now() - 2, now(), 5000)).length > 100);

    // all of it
    await bb3.write(`SENS:HIST:DEL 0,${now()},""`);
    assert.deepEqual((await getEvents(bb3)).filter(e => e.type !== "DETAIL_STARTED"), []);
    assert.ok((await getCatalog(bb3)).some(f => f.source === source), "a module in a slot stays");
});

test("history: the limits of a rule and of the disk", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    const limits = await getLimits(bb3);
    assert.deepEqual([limits.maxSize, limits.minFree], [20, 10]);
    assert.ok(limits.size > 0 && limits.free > 0 && limits.free <= limits.diskSize);

    // a changed rule goes on in a new file
    for (let i = 0; i < 3; i++) {
        await bb3.write(`SENS:HIST:RULE "${source}","all","u.mon,i.mon","",0,0,0,0,${i < 2 ? 0 : 1000}`);
        await sleep(2500);
    }
    // more than 1000 bytes: only the file that is written stays
    await waitFor(() => getDetailFiles(bb3.sim, source, "all").length === 1, "the limit of the rule");

    // nothing is allowed
    await bb3.write("SENS:HIST:LIM 0,0");
    await waitFor(async () => (await getEvents(bb3)).some(e => e.type === "DETAIL_STOPPED" && e.text === "disk limits"), "disk limits");
    await bb3.write("SENS:HIST:LIM 0,0");
    await waitFor(() => getDetailFiles(bb3.sim, source, "all").length === 0, "no detail files");
    const time = now();
    await sleep(2500);
    assert.deepEqual(await getData(bb3, source, "u.mon", time - 60, now(), 5000), []);
    assert.ok((await getEvents(bb3)).some(e => e.type === "MODULE_STARTED"), "the events of the last day stay");

    await bb3.write("SENS:HIST:LIM 20,0");
    await sleep(2500);
    assert.ok((await getData(bb3, source, "u.mon", now() - 1.5, now(), 5000)).length > 100);
    assert.ok((await getLimits(bb3)).maxSize === 20);
});

test("history: the rules and the detail after a power cut, without the database", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const sim = bb3.sim;
    const folder = path.join(sim.stateDir, "history");
    const source = await getSource(bb3, 1);
    await bb3.write(`SENS:HIST:RULE "${source}","all","u.mon","",0.01,0,0,0,0`);
    const start = now();
    await waitFor(() => getDetailFiles(sim, source, "all").length > 0, "the detail file", WRITE_PERIOD_MS + 5000);
    await sleep(500);
    await sim.kill();
    bb3.close();

    // the last chunk was not completely written
    const [name] = getDetailFiles(sim, source, "all");
    const file = path.join(folder, "samples", source, "detail", "all", name);
    const size = fs.statSync(file).size;
    fs.appendFileSync(file, fs.readFileSync(file).subarray(size - 60, size - 20));

    const from = start - 5;
    let samples;
    let again = await sim.startAgain();
    try {
        assert.equal(await getSource(again, 1), source);
        assert.equal(fs.statSync(file).size, size);
        assert.deepEqual((await getRules(again, source)).map(r => r.name), ["output", "all"]);
        const cut = (await getEvents(again)).findLast(e => e.type === "STARTED").time;
        samples = await getData(again, source, "u.mon", from, cut - 0.1, 10000);
        assert.ok(samples.length > 300, `${samples.length} samples`);
        await waitFor(async () => (await getData(again, source, "u.mon", now() - 1, now(), 1000)).length > 0, "the rule goes on");
    } finally {
        await sim.kill();
        again.close();
    }

    for (const databaseFile of fs.readdirSync(folder).filter(databaseFile => databaseFile.startsWith("history.db"))) {
        fs.rmSync(path.join(folder, databaseFile));
    }
    again = await sim.startAgain();
    try {
        assert.equal(await getSource(again, 1), source);
        assert.deepEqual((await getRules(again, source)).map(r => r.name), ["output"]);
        const last = samples.at(-1).time + 0.001;
        assert.deepEqual((await getData(again, source, "u.mon", from, last, 10000)).slice(0, 300), samples.slice(0, 300));
    } finally {
        await sim.stop(again);
        again.close();
    }
});

test("history: the detail of analog inputs at their maximum rate", { slots: { 1: "mio168plus" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    const fields = (await getCatalog(bb3)).filter(f => f.source === source && f.bits === 0).map(f => f.field);
    assert.equal(fields.length, 4);
    await bb3.write(`SENS:HIST:RULE "${source}","fast","${fields}","",0,0,0,0,0`);
    await sleep(3000);
    const start = now();
    // over a write to the disk
    await sleep(WRITE_PERIOD_MS + 2000);
    const end = now() - 1.5;
    for (const field of fields) {
        const samples = await getData(bb3, source, field, start, start + 0.02, 10000);
        const period = samples[0].length;
        assert.ok(period <= 1 / 16000 + 1e-9, `${field}: the period ${period}`);
        assertNear(samples.length, 0.02 / period, { abs: 3 });
        // nothing is missing
        const points = await getData(bb3, source, field, start, end, 100);
        assert.equal(points.length, 100);
        assertNear(points.reduce((sum, p) => sum + p.valid, 0), end - start, { rel: 0.005 });
    }
    // the start of the rule changes the ADC rate and restarts the streams, that
    // may lose readings: only before the start
    const lost = (await getEvents(bb3)).filter(e => e.type === "SAMPLES_LOST" && (e.time >= start || e.text.includes("too slow")));
    assert.deepEqual(lost, []);
});

test("history: the detail tells where samples are missing", { slots: { 1: "dcp405plus", 2: "mio168plus" }, simOnly: true }, async bb3 => {
    const sim = bb3.sim;
    const dcp = await getSource(bb3, 1);
    const mio = await getSource(bb3, 2);
    const inputs = (await getCatalog(bb3)).filter(f => f.source === mio && f.bits === 0).map(f => f.field);
    await deleteRules(bb3, dcp);
    await bb3.write(`SENS:HIST:RULE "${dcp}","slow","i.mon","",0.01,0,0,0,0`);
    await bb3.write(`SENS:HIST:RULE "${dcp}","on","u.mon","output_enable = 1",0,0,0,0,0`);
    // a new file at each write to the disk
    await bb3.write(`SENS:HIST:RULE "${mio}","fast","${inputs}","",0,0,0,0,8000000`);
    await sleep(3000);
    const start = now();
    for (let i = 0; i < 2; i++) {
        await setOutput(bb3, true);
        await sleep(WRITE_PERIOD_MS + 1500);
        await setOutput(bb3, false);
        await sleep(1000);
    }
    await sleep(WRITE_PERIOD_MS + 1000);
    assert.deepEqual((await getEvents(bb3)).filter(e => e.type === "SAMPLES_LOST" && e.time > start), []);

    // the streams can restart at the start of the rules, after it nothing is missing
    const getAfter = list => list.filter(run => run.end > start);
    for (const [source, rule, fields, minFiles] of [[dcp, "slow", ["i.mon"], 1], [mio, "fast", inputs, 2]]) {
        const runs = getDetailRuns(sim, source, rule);
        assert.deepEqual(Object.keys(runs).sort(), [...fields].sort());
        for (const field of fields) {
            const [run, ...others] = getAfter(runs[field]);
            assert.equal(others.length, 0, `${field}: ${others.length + 1} parts`);
            assert.ok(run.complete && run.chunks >= 2 && run.files.size >= minFiles, `${field}: ${run.chunks} chunks, ${run.files.size} files`);
            assertNear(run.count * run.period, run.end - run.time, { rel: 0.002 });
        }
    }

    // a part each time the output was on
    const on = getAfter(getDetailRuns(sim, dcp, "on")["u.mon"]);
    assert.equal(on.length, 2);
    for (const run of on) {
        assert.ok(run.complete && run.chunks >= 2, `${run.chunks} chunks`);
        assertNear(run.count * run.period, WRITE_PERIOD_MS / 1000 + 1.5, { abs: 0.5 });
    }
});

////////////////////////////////////////////////////////////////////////////////
// What the module tells about its fields

const getSetValues = async bb3 => (await getEvents(bb3)).filter(e => e.type === "SET_VALUE");

test("history: the power, the rule of the module and the energy", { slots: { 1: "dcp405plus", 2: "demo-psu" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    const rule = { name: "output", fields: "u.mon,i.mon,p.mon", condition: "output_enable = 1", period: 0.001, before: 3, after: 3, keep: 86400, size: 0 };
    assert.deepEqual(await getRules(bb3, source), [rule]);
    assert.deepEqual(await getRules(bb3, await getSource(bb3, 2)), [{ ...rule, period: 0.01, before: 5, after: 5, keep: 604800 }]);
    assert.deepEqual(await getRules(bb3, "bb3"), []);

    await bb3.write("INST:SEL CH1");
    await bb3.write("SIMU:LOAD 10");
    await bb3.write("CURR 2");
    await bb3.write("VOLT 5");
    await sleep(3500);
    await setOutput(bb3, true);
    await sleep(6000);
    await setOutput(bb3, false);
    await sleep(3500);

    const events = await getEvents(bb3);
    const on = events.find(e => e.type === "OUTPUT_ON").time;
    const off = events.find(e => e.type === "OUTPUT_OFF").time;
    const steady = p => p.time > on + 1 && p.time + p.length < off - 0.5;

    const samples = (await getData(bb3, source, "p.mon", on, off, 10000)).filter(steady);
    assertNear(samples.length, (off - on - 1.5) / 0.001, { abs: 50 });
    for (const sample of samples) {
        assertNear(sample.avg, 2.5, { abs: 0.1 });
    }
    // (made of blocks of 64 samples, each is in the point it starts in)
    const seconds = (await getData(bb3, source, "p.mon", Math.floor(on), Math.floor(on) + 6, 6)).filter(steady);
    assert.ok(seconds.length >= 3 && seconds.every(p => p.length === 1 && Math.abs(p.avg - 2.5) < 0.1 && Math.abs(p.valid - 1) < 0.07), JSON.stringify(seconds));

    const from = Math.floor(on) - 1;
    const to = Math.ceil(off) + 1;
    const [energy, time] = parse(await bb3.query(`SENS:HIST:INT? "${source}","p.mon",${from},${to}`));
    assertNear(energy, 2.5 * (off - on), { rel: 0.07 });
    assertNear(time, to - from, { abs: 0.1 });
    const [charge] = parse(await bb3.query(`SENS:HIST:INT? "${source}","i.mon",${from},${to}`));
    assertNear(charge, 0.5 * (off - on), { rel: 0.07 });
    // the power has every reading the voltage has
    const all = [from - 60, to];
    const [, voltageTime] = parse(await bb3.query(`SENS:HIST:INT? "${source}","u.mon",${all}`));
    const [, powerTime] = parse(await bb3.query(`SENS:HIST:INT? "${source}","p.mon",${all}`));
    assertNear(powerTime, voltageTime, { abs: 0.02 });
    assert.deepEqual(parse(await bb3.query(`SENS:HIST:INT? "${source}","i.mon",0,1000`)), [0, 0]);

    // the user changes and deletes the rule of the module, and brings it back
    await bb3.write(`SENS:HIST:RULE "${source}","output","u.mon","",0.1,0,0,0,0`);
    assert.deepEqual((await getRules(bb3, source)).map(r => r.fields), ["u.mon"]);
    await bb3.write(`SENS:HIST:RULE:DEL "${source}","output"`);
    assert.deepEqual(await getRules(bb3, source), []);
    await bb3.expectError(`SENS:HIST:RULE:DEL "${source}","output"`, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    await bb3.write(`SENS:HIST:RULE:DEF "${source}"`);
    assert.deepEqual(await getRules(bb3, source), [rule]);
});

test("history: the set values", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const sim = bb3.sim;
    const source = await getSource(bb3, 1);
    await bb3.write("INST:SEL CH1");
    await sleep(1500);
    // the values of the module at its first start, once
    const first = await getSetValues(bb3);
    const names = first.map(e => e.field);
    assert.ok(names.includes("u.set") && names.includes("ovp.level"), `${names}`);
    assert.equal(new Set(names).size, names.length, `${names}`);
    assert.ok(first.every(e => e.text === "first value"));

    const start = now();
    await bb3.write("VOLT 3");
    await sleep(500);
    await bb3.write("CURR 0.5");
    await sleep(500);
    const changes = (await getSetValues(bb3)).slice(first.length);
    assert.deepEqual(changes.map(e => [e.source, e.slot, e.channel, e.field, e.value, e.text]), [
        [source, 1, 1, "u.set", 3, ""],
        [source, 1, 1, "i.set", 0.5, ""],
    ]);
    assertNear(changes[0].time, start, { abs: 0.2 });

    // many changes: a few events, the last one has the last value
    const count = 400;
    for (let i = 1; i <= count; i++) {
        await bb3.write(`VOLT ${(i / 100).toFixed(2)}`);
    }
    await bb3.query("*OPC?");
    const seconds = now() - start - 1;
    await sleep(500);
    const fast = (await getSetValues(bb3)).slice(first.length + 2);
    assert.ok(fast.length >= 1 && fast.length <= seconds * 10 + 3, `${fast.length} events in ${seconds} s`);
    assert.equal(fast.at(-1).value, 4);
    const leftOut = fast.reduce((sum, e) => sum + (parseInt(e.text) || 0), 0);
    assert.ok(leftOut > 0 && fast.length + leftOut <= count, `${fast.length} + ${leftOut}`);

    // the same values after a restart: no events
    const before = (await getSetValues(bb3)).length;
    await sim.stop(bb3);
    bb3.close();
    const again = await sim.startAgain();
    try {
        await getSource(again, 1);
        await sleep(1500);
        const after = (await getSetValues(again)).slice(before);
        const values = new Map((await getSetValues(again)).slice(0, before).map(e => [e.field, e.value]));
        for (const event of after) {
            assert.notEqual(event.value, values.get(event.field), event.field);
            values.set(event.field, event.value);
        }
        assert.equal(new Set(after.map(e => e.field)).size, after.length, JSON.stringify(after));
    } finally {
        await sim.stop(again);
        again.close();
    }
});

test("history: a function doesn't fill the history with set values", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    await getSource(bb3, 1);
    for (const command of [
        "INST:SEL CH1", "VOLT:MODE FUNC", "VOLT:FUNC:SHAP TRI", "VOLT:FUNC:FREQ 3", "VOLT:FUNC:AMPL 10", "VOLT:FUNC:OFFS 6",
        "CURR:MODE FUNC", "CURR:FUNC:SHAP DC", "CURR:FUNC:AMPL 1", "TRIG:SOUR IMM", "OUTP ON,(@101)"
    ]) {
        await bb3.write(command);
    }
    await sleep(500);
    const start = now();
    await bb3.write("INIT");
    await sleep(20000);
    await bb3.write("ABOR");
    const end = now();
    await bb3.write("OUTP OFF,(@101)");
    await bb3.write("VOLT:MODE FIX");
    await bb3.write("VOLT 3.5");

    // 60 in a row, then one for each 10 s
    const getVoltages = async () => (await getSetValues(bb3)).filter(e => e.field === "u.set" && e.time >= start);
    // the last value comes at the latest after 10 s, with the time of its change
    const last = await waitFor(async () => {
        const event = (await getVoltages()).at(-1);
        return event?.value === 3.5 && event;
    }, "the last value", 12000);
    assertNear(last.time, end, { abs: 0.5 });
    const events = await getVoltages();
    assert.ok(events.length >= 50 && events.length <= 64, `${events.length} events`);
    assert.ok(events.some(e => parseInt(e.text) > 100), events.map(e => e.text).join(", "));
});

test("history: the readings missing at a restart of the stream", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    await sleep(3000);
    // the streams go faster for this rule
    await bb3.write(`SENS:HIST:RULE "${source}","fast","u.mon","",0,0,0,0,0`);
    const events = await waitFor(async () => {
        const list = (await getEvents(bb3)).filter(e => e.type === "SAMPLES_LOST");
        return list.length > 0 && list;
    }, "SAMPLES_LOST", WRITE_PERIOD_MS + 3000);
    // the current can miss some too: the module changes the rate of its ADC, and
    // the streams can restart once more at the start of the module
    assert.ok(events.every(e => e.source === source && e.slot === 1 && e.channel === 1 && ["u.mon", "i.mon"].includes(e.field)));
    assert.equal(events.find(e => e.field === "u.mon")?.text, "the stream was restarted");
    assert.ok(events.every(e => e.value > 0 && e.value < 0.2), JSON.stringify(events));
});

////////////////////////////////////////////////////////////////////////////////
// The push port

test("history: the data as frames of the push port", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    const field = (await getCatalog(bb3)).find(f => f.source === source && f.field === "u.mon");
    assert.match(field.color, /^\w+=#[0-9a-fA-F]{6}/);

    await bb3.write(`SENS:HIST:RULE "${source}","detail","u.mon","",0.01,0,0,0,0`);
    await sleep(5000);
    const to = Math.floor(now()) - 1;
    const range = `${to - 4},${to}`;
    await bb3.expectError(`SENS:HIST:REQ 1,"${source}","u.mon",${range}`, SCPI_ERROR_PUSH_PORT_ONLY);

    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    const other = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        const request = async (id, args) => {
            assert.deepEqual(await push.command(`SENS:HIST:REQ ${id},${args}`), []);
            const frame = await waitFor(() => push.frames.find(([type, payload]) =>
                type === FRAME_HISTORY_DATA && payload.readUInt32LE(0) === id), `the answer ${id}`);
            return parseHistoryData(frame[1]);
        };

        // the same points as DATA?, the samples and longer ones
        for (const [id, points] of [[4000000000, 1000], [2, 3]]) {
            const answer = await request(id, `"${source}","u.mon",${range},${points}`);
            assert.equal(answer.error, 0);
            const expected = await getData(bb3, source, "u.mon", to - 4, to, points);
            const got = answer.segments.flatMap(s => s.points.map((p, i) => ({ time: s.time + i * s.period, length: s.period, ...p })));
            assert.equal(got.length, expected.length);
            got.forEach((p, i) => {
                assertNear(p.time, expected[i].time, { abs: 0.003 });
                for (const name of ["length", "min", "max", "avg", "valid"]) {
                    assertNear(p[name], expected[i][name], { abs: 1e-4, rel: 1e-5 });
                }
            });
            assert.ok(answer.segments.length < expected.length || points === 3);
            assert.equal(answer.segments.at(-1).samples, points === 1000);
        }

        assert.deepEqual(await request(3, `"${source}","nothing",${range}`), { id: 3, error: SCPI_ERROR_ILLEGAL_PARAMETER_VALUE, segments: [] });
        assert.deepEqual(await push.command(`SENS:HIST:REQ 5,"${source}","u.mon",${range},1000001`), [SCPI_ERROR_DATA_OUT_OF_RANGE]);

        // a request whose connection is closed before the answer
        const gone = await PushClient.connect(bb3.host, bb3.sim.pushPort);
        gone.socket.write(`SENS:HIST:REQ 6,"${source}","u.mon",0,${to},1000000\n`);
        gone.close();
        assert.equal((await request(7, `"${source}","u.mon",${range}`)).error, 0);
        assert.ok(!other.frames.some(([type]) => type === FRAME_HISTORY_DATA));
    } finally {
        push.close();
        other.close();
    }
});

////////////////////////////////////////////////////////////////////////////////
// The time and the export

test("history: bookmarks at a given time", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    await getSource(bb3, 1);
    const time = parseFloat(await bb3.query("SENS:HIST:TIME?"));
    assertNear(time, now(), { abs: 0.5 });
    await bb3.write('SENS:HIST:BOOK "now"');
    await bb3.write(`SENS:HIST:BOOK "earlier",${time - 100}`);
    await bb3.write(`SENS:HIST:BOOK "channel",(@101),${time - 50}`);
    await bb3.expectError(`SENS:HIST:BOOK "later",${time + 100}`, SCPI_ERROR_DATA_OUT_OF_RANGE);
    await bb3.expectError('SENS:HIST:BOOK "text","text"', -104);
    const bookmarks = await waitFor(async () => {
        const list = (await getEvents(bb3)).filter(e => e.type === "BOOKMARK");
        return list.length === 3 && list;
    }, "the bookmarks");
    // in the order of their time
    assert.deepEqual(bookmarks.map(e => [e.text, e.slot, e.channel]), [["earlier", 0, 0], ["channel", 1, 1], ["now", 0, 0]]);
    assertNear(bookmarks[0].time, time - 100, { abs: 0.002 });
});

async function getExport(bb3) {
    const [state, progress, period, file] = parse(await bb3.query("SENS:HIST:EXP?"));
    return { state, progress, period, file };
}

// the finished export of the fields ([source, field]) as a recording
async function exportDlog(bb3, from, to, period, fields) {
    const file = "/Recordings/history-test.dlog";
    await bb3.write(`SENS:HIST:EXP ${from},${to},"${file}",${period},${fields.map(([source, field]) => `"${source}","${field}"`).join(",")}`);
    const result = await waitFor(async () => {
        const status = await getExport(bb3);
        return status.state !== "RUNNING" && status;
    }, "the export");
    assert.deepEqual([result.state, result.progress, result.file], ["DONE", 1, file]);
    return { ...readRecording(path.join(bb3.sim.stateDir, "storage", "Recordings", "history-test.dlog")), exportPeriod: result.period };
}

test("history: the export to a DLOG file", { slots: { 1: "dcp405plus", 2: "mio168plus" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, 1);
    const mio = await getSource(bb3, 2);
    assert.deepEqual(await getExport(bb3), { state: "NONE", progress: 0, period: 0, file: "" });
    await deleteRules(bb3, source);
    await deleteRules(bb3, mio);
    await recordAlways(bb3, source, "u.mon,p.mon", 1);
    // the fast samples start with the output
    await bb3.write(`SENS:HIST:RULE "${source}","on","u.mon","output_enable = 1",0.01,0,0,0,0`);
    await recordAlways(bb3, mio, "ain[0].value", 0.1);
    await recordAlways(bb3, "bb3", "din", 0.1);
    await bb3.write("INST:SEL CH1");
    await bb3.write("CURR 1");
    await bb3.write("VOLT 5");
    // what the rules of the modules recorded is before the exported time
    await sleep(3500);
    await bb3.write("SIMU:PIN1 ON");
    await setOutput(bb3, true);
    await sleep(1500);
    await bb3.write(`SENS:HIST:BOOK "a text longer than a bookmark of a DLOG file \u010d"`);
    await sleep(2500);
    const to = Math.floor(now());
    const from = to - 6;
    const on = (await getEvents(bb3)).find(e => e.type === "OUTPUT_ON").time;
    const bookmark = (await getEvents(bb3)).find(e => e.type === "BOOKMARK").time;
    // until the last sample of 1 s is over
    await sleep(2500);

    // the period of the fastest samples
    const fields = [["bb3", "din"], [source, "u.mon"], [source, "p.mon"], [mio, "ain[0].value"]];
    const dlog = await exportDlog(bb3, from, to, 0, fields);
    assert.equal(dlog.exportPeriod, 0.01);
    assertNear(dlog.period, 0.01, { abs: 1e-8 });
    assert.deepEqual([dlog.startTime, dlog.rows.length, dlog.comment], [from, 600, "Field history"]);
    assertNear(dlog.duration, 6, { abs: 1e-9 });
    assert.deepEqual(dlog.columns.map(c => [c.label, c.module, c.slot, c.channel, c.dataType === DATA_TYPE_BIT]), [
        ["DIN1", "BB3+", undefined, 1, true],
        ["DIN2", "BB3+", undefined, 1, true],
        ["DIN3", "BB3+", undefined, 1, true],
        ["U", "DCP405+", 1, 1, false],
        ["P", "DCP405+", 1, 1, false],
        ["AIN1", "MIO168+", 2, 3, false],
    ]);
    assert.deepEqual([dlog.columns[0].pinLabel, dlog.columns[3].slotLabel], ["DIN1", "DCP405+ #1"]);
    assert.ok(dlog.columns.every(c => c.color !== "" && c.channelColor !== "" && c.rangeMin < c.rangeMax));
    assert.ok(dlog.columns[3].rangeMax >= 40, "the full range of the voltage");
    const timeOf = i => from + (i + 0.5) * 0.01;
    // no gaps, but where the slow samples of U end and the fast ones start one is left out if its middle is in the fast ones
    const isMissing = ({ values }) => values.slice(3).some(value => Number.isNaN(value));
    assert.ok(dlog.rows.every((r, i) => r.valid && (!isMissing(r) || Math.abs(timeOf(i) - on) < 0.7)),
        JSON.stringify(dlog.rows.map((r, i) => [timeOf(i) - on, ...r.values]).filter((_, i) => isMissing(dlog.rows[i]))));
    const numMissing = dlog.rows.filter(isMissing).length;
    assert.ok(numMissing <= 52, `${numMissing} rows, ${dlog.rows.map((r, i) => [timeOf(i) - on, ...r.values]).filter((_, i) => isMissing(dlog.rows[i])).slice(0, 3)}`);
    dlog.rows.forEach(({ values }, i) => {
        if (timeOf(i) > on + 0.3) {
            assertNear(values[3], 5, { abs: 0.05 });
        }
        if (timeOf(i) < Math.floor(on) - 1) {
            assert.ok(Math.abs(values[3]) < 0.1 && values[0] === 0, `${i}: ${values}`);
        }
        assert.ok(values[1] === 0 && values[2] === 0);
    });
    assert.equal(dlog.rows.at(-1).values[0], 1);
    assert.deepEqual(dlog.bookmarks.map(b => b.text), ["a text longer than a book"]);
    assertNear(dlog.bookmarks[0].row, (bookmark - from) / 0.01 - 0.5, { abs: 0.7 });

    // longer rows: the averages of the samples
    const seconds = await exportDlog(bb3, from, to, 2, [[source, "u.mon"], ["bb3", "din"]]);
    assert.equal(seconds.rows.length, 3);
    for (const [i, { values }] of seconds.rows.entries()) {
        const start = from + 2 * i;
        // the slow ones before it can be in two rows
        if (start > on + 0.3) {
            const samples = await getData(bb3, source, "u.mon", start, start + 2);
            assert.ok(samples.length > 195, `${samples.length} samples`);
            assertNear(values[0], samples.reduce((sum, p) => sum + p.avg, 0) / samples.length, { abs: 1e-3 });
        }
    }

    // nothing was recorded then
    const empty = await exportDlog(bb3, 1000, 1010.5, 0, [[source, "u.mon"], ["bb3", "din"]]);
    assert.equal(empty.exportPeriod, 1);
    assert.deepEqual([empty.rows.length, empty.bookmarks], [11, []]);
    assert.ok(empty.rows.every(r => !r.valid && Number.isNaN(r.values[0])));

    // the errors, and an export that is aborted
    const args = `"/Recordings/other.dlog",0,"${source}","u.mon"`;
    const other = path.join(bb3.sim.stateDir, "storage", "Recordings", "other.dlog");
    await bb3.expectError(`SENS:HIST:EXP ${to},${from},${args}`, SCPI_ERROR_DATA_OUT_OF_RANGE);
    await bb3.expectError(`SENS:HIST:EXP ${from},${from},${args}`, SCPI_ERROR_DATA_OUT_OF_RANGE);
    await bb3.expectError(`SENS:HIST:EXP ${from},${to},${args},"${source}"`, -109);
    await bb3.expectError(`SENS:HIST:EXP ${from},${to},${args},"${source}","nope"`, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    await bb3.expectError(`SENS:HIST:EXP ${from},${to},"/nope/other.dlog",0,"${source}","u.mon"`, SCPI_ERROR_MASS_STORAGE_ERROR);
    await bb3.expectError(`SENS:HIST:EXP 0,${to},"/Recordings/other.dlog",0.001,"${source}","u.mon"`, SCPI_ERROR_TOO_MUCH_DATA);
    await bb3.expectError(`SENS:HIST:EXP ${from},${to},${args}${`,"${mio}","din"`.repeat(4)}`, SCPI_ERROR_TOO_MUCH_DATA);
    assert.ok(!fs.existsSync(other));
    await bb3.write(`SENS:HIST:EXP ${to - 200000},${to},"/Recordings/other.dlog",0.001,"${source}","u.mon"`);
    await bb3.expectError(`SENS:HIST:EXP ${from},${to},${args}`, SCPI_ERROR_EXECUTION_ERROR);
    assert.equal((await getExport(bb3)).state, "RUNNING");
    assert.ok(fs.existsSync(other));
    await bb3.write("SENS:HIST:EXP:ABOR");
    assert.equal((await getExport(bb3)).state, "ABORTED");
    assert.ok(!fs.existsSync(other));
    // the history goes on
    assert.ok((await getData(bb3, source, "u.mon", now() - 5, now())).length >= 3);
});
