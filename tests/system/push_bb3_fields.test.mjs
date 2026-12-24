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

// The fields of BB3+ itself, the push port slot 0 (src/bb3/bb3_fields.h): the
// catalog with the din field, its value from the input pins (SIMUlator:PIN1
// .. PIN3), and its samples from the DIN sampler of the simulator, here the
// test counter (BB3PLUS_TEST_DIN_HZ): the readings count up by one every
// millisecond, bit 0 is DIN1.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { REPO_ROOT, test } from "../lib/bb3test.mjs";
import { FRAME_FIELD_CATALOG, PushClient } from "../lib/push.mjs";

const FRAME_LOG = 3;
const FRAME_FIELD_VALUES = 6;
const FRAME_SAMPLES = 7;
const FRAME_SAMPLES_RANGE = 8;

const BB3_FIELD_TYPE_INT32 = 7;
const BB3_FIELD_FLAG_SAMPLED = 1 << 1;

const SCPI_ERROR_DATA_OUT_OF_RANGE = -222;
const SCPI_ERROR_ILLEGAL_PARAMETER_VALUE = -224;

// the max sample rate of the simulator DIN sampler
const MAX_RATE = 1000000;
// the test counter: one step per millisecond
const TEST_DIN_HZ = 1000;

const options = { simOnly: true, env: { BB3PLUS_TEST_DIN_HZ: String(TEST_DIN_HZ) } };

const master = JSON.parse(fs.readFileSync(path.join(REPO_ROOT, "src", "bb3-plus-shared.eez-project"), "utf8"));

// the value of the master color in each theme, as BB3+ sends it
function colorPerTheme(name) {
    const index = master.colors.findIndex(color => color.name === name);
    assert.notEqual(index, -1, name);
    return master.themes.map(theme => `${theme.name}=${theme.colors[index].toUpperCase()}`).join(";");
}

async function connect(bb3, fields = false) {
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    if (fields) {
        assert.deepEqual(await push.command("SUBS:FIEL 10"), []);
    }
    return push;
}

async function waitFor(condition, what) {
    for (let i = 0; i < 100; i++) {
        const result = condition();
        if (result) {
            return result;
        }
        await sleep(50);
    }
    assert.fail(`timeout: ${what}`);
}

// the newest value of the din field (index 0) of the slot 0
function dinValue(push) {
    let value;
    for (const [type, payload] of push.frames) {
        if (type !== FRAME_FIELD_VALUES || payload[0] !== 0) {
            continue;
        }
        const count = payload.readUInt16LE(1);
        let pos = 3;
        for (let i = 0; i < count; i++) {
            const index = payload.readUInt16LE(pos);
            const size = payload[pos + 2];
            if (index === 0 && size === 4) {
                value = payload.readInt32LE(pos + 3);
            }
            pos += 3 + size;
        }
    }
    return value;
}

// the FRAME_SAMPLES of the din field of the slot 0: { generation, seq, period, values }
function samples(push, from = 0) {
    const result = [];
    for (const [type, payload] of push.frames.slice(from)) {
        if (type !== FRAME_SAMPLES || payload[0] !== 0 || payload.readUInt16LE(1) !== 0) {
            continue;
        }
        const count = payload.readUInt32LE(12);
        const values = [];
        for (let i = 0; i < count; i++) {
            values.push(payload.readFloatLE(16 + 4 * i));
        }
        result.push({ generation: payload[3], seq: payload.readUInt32LE(4), period: payload.readFloatLE(8), values });
    }
    return result;
}

// the values of the frames by sample number
function bySeq(frames) {
    const values = new Map();
    for (const frame of frames) {
        frame.values.forEach((value, i) => values.set(frame.seq + i, value));
    }
    return values;
}

// the msg of the FRAME_LOG records of the category
function logMessages(push, category) {
    return push.frames
        .filter(([type]) => type === FRAME_LOG)
        .map(([, payload]) => JSON.parse(payload.toString("utf8")))
        .filter(record => record.cat === category)
        .map(record => record.msg);
}

// The samples of one generation, every reading: no gap, the counter steps by
// one (mod 8) after about readingsPerStep readings. Returns the number of
// steps.
function checkCounter(frames, readingsPerStep) {
    assert.ok(frames.length > 0, "no samples");
    const generation = frames.at(-1).generation;
    const last = frames.filter(frame => frame.generation === generation);
    for (let i = 1; i < last.length; i++) {
        assert.equal(last[i].seq, last[i - 1].seq + last[i - 1].values.length, "consecutive samples");
    }
    const values = last.flatMap(frame => frame.values);
    let steps = 0;
    let run = 0;
    for (let i = 1; i < values.length; i++) {
        assert.ok(Number.isInteger(values[i]) && values[i] >= 0 && values[i] <= 7, `reading ${values[i]}`);
        run++;
        if (values[i] !== values[i - 1]) {
            assert.equal(values[i], (values[i - 1] + 1) % 8, `reading ${i}: ${values[i - 1]} -> ${values[i]}`);
            // the first run started before the samples
            if (steps > 0) {
                assert.ok(Math.abs(run - readingsPerStep) <= 1, `${run} readings in a step, expected ${readingsPerStep}`);
            }
            steps++;
            run = 0;
        }
    }
    return steps;
}

test("bb3 fields: the slot 0 catalog has din, its value follows the input pins", options, async bb3 => {
    const push = await connect(bb3, true);
    try {
        const catalog = await waitFor(() => push.catalogs(0).at(-1), "the catalog of the slot 0");
        assert.equal(catalog.state, "ok");
        assert.equal(catalog.moduleName, "BB3+");
        assert.equal(catalog.slotLabel, "BB3+");
        assert.equal(catalog.moduleType, undefined);
        const color = colorPerTheme("channel24");
        assert.equal(catalog.slotColor, color);
        assert.equal(catalog.fields.length, 1);

        const din = catalog.fields[0];
        assert.equal(din.index, 0);
        assert.equal(din.name, "din");
        assert.equal(din.type, BB3_FIELD_TYPE_INT32);
        assert.equal(din.flags, BB3_FIELD_FLAG_SAMPLED);
        assert.equal(din.size, 4);
        assert.equal(din.maxSampleRate, MAX_RATE);
        assert.equal(din.label, "DIN");
        assert.equal(din.bits, 3);
        assert.equal(din.color, color);
        assert.equal(din.channelLabel, "DIN");
        assert.equal(din.channelColor, color);
        assert.deepEqual(din.pinLabels, ["DIN1", "DIN2", "DIN3"]);

        // the modules are in the slots 1 - 5
        assert.ok(push.catalogs(1).length > 0, "no catalog of the slot 1");

        await waitFor(() => dinValue(push) === 0, "din 0");
        await bb3.write("SIMU:PIN1 ON");
        await bb3.write("SIMU:PIN3 ON");
        await waitFor(() => dinValue(push) === 5, "din 5 (DIN1, DIN3)");
        await bb3.write("SIMU:PIN1 OFF");
        await bb3.write("SIMU:PIN3 OFF");
        await bb3.write("SIMU:PIN2 ON");
        await waitFor(() => dinValue(push) === 2, "din 2 (DIN2)");
        await bb3.write("SIMU:PIN2 OFF");
    } finally {
        push.close();
    }
});

test("bb3 fields: SUBS:SAMP 0,din gets every reading of the sampler", options, async bb3 => {
    const push = await connect(bb3);
    try {
        assert.deepEqual(await push.command('SUBS:SAMP 0,"din",0.0001'), []);
        await sleep(300);
        const from = push.frames.length;
        await sleep(1000);

        const frames = samples(push, from);
        for (const frame of frames) {
            assert.ok(Math.abs(frame.period - 0.0001) < 1e-9, `period ${frame.period}`);
        }
        const steps = checkCounter(frames, 10);
        assert.ok(steps >= 800 && steps <= 1200, `${steps} counter steps in 1 s`);

        const ranges = push.frames.filter(([type, payload]) => type === FRAME_SAMPLES_RANGE && payload[0] === 0);
        assert.ok(ranges.length > 0, "no FRAME_SAMPLES_RANGE");
        assert.equal(ranges[0][1].readFloatLE(3), 0);
        assert.equal(ranges[0][1].readFloatLE(7), 255);

        const outputFrom = push.frames.length;
        assert.deepEqual(await push.command('SUBS:SAMP? 0,"din"'), []);
        assert.equal(parseFloat(push.outputs(outputFrom)[0]), 0.0001);

        // faster than the sampler can: every reading at its max rate
        assert.deepEqual(await push.command('SUBS:SAMP 0,"din",1e-7'), []);
        await sleep(300);
        const fastFrom = push.frames.length;
        await sleep(300);
        const fast = samples(push, fastFrom);
        assert.ok(fast.length > 0, "no samples at the max rate");
        for (const frame of fast) {
            assert.ok(Math.abs(frame.period - 1 / MAX_RATE) < 1e-12, `period ${frame.period}`);
        }
        checkCounter(fast, MAX_RATE / TEST_DIN_HZ);
    } finally {
        push.close();
    }
});

test("bb3 fields: a slower subscription gets the reading in the middle of the block", options, async bb3 => {
    const averaging = await connect(bb3);
    const all = await connect(bb3);
    try {
        assert.deepEqual(await averaging.command('SUBS:SAMP 0,"din",0.0005'), []);
        assert.deepEqual(await all.command('SUBS:SAMP 0,"din",0.0001'), []);
        await sleep(300);
        const from = averaging.frames.length;
        const allFrom = all.frames.length;
        await sleep(1000);

        const n = 5;
        const frames = samples(averaging, from);
        assert.ok(frames.length > 0, "no samples");
        for (const frame of frames) {
            assert.ok(Math.abs(frame.period - n * 0.0001) < 1e-9, `period ${frame.period}`);
        }
        const readings = bySeq(samples(all, allFrom));
        let checked = 0;
        for (const [seq, value] of bySeq(frames)) {
            const block = [];
            for (let i = 0; i < n; i++) {
                block.push(readings.get(seq * n + i));
            }
            if (block.some(reading => reading === undefined)) {
                continue;
            }
            assert.equal(value, block[Math.floor((n - 1) / 2)], `sample ${seq}`);
            checked++;
        }
        assert.ok(checked > 1000, `${checked} samples checked`);
    } finally {
        averaging.close();
        all.close();
    }
});

test("bb3 fields: the sampler goes back to the period of the history when a subscription ends", options, async bb3 => {
    // the field history needs the readings every millisecond all the time
    const HISTORY = / period 0\.001 s/;
    const SUBSCRIPTION = / period 0\.0001 s/;

    const push = await connect(bb3);
    try {
        assert.deepEqual(await push.command("SUBS:LOG 3"), []);
        assert.deepEqual(await push.command('SUBS:SAMP 0,"din",0.0001'), []);
        await waitFor(() => logMessages(push, "din").some(msg => SUBSCRIPTION.test(msg)), "the sampler at 0.1 ms");
        await waitFor(() => samples(push).length > 0, "samples");

        assert.deepEqual(await push.command('SUBS:SAMP 0,"din",0'), []);
        await waitFor(() => HISTORY.test(logMessages(push, "din").at(-1)), "the sampler back at 1 ms");
        await sleep(100);
        const from = push.frames.length;
        await sleep(300);
        assert.equal(samples(push, from).length, 0, "samples after the end of the subscription");

        // the subscriptions of a connection end with it
        assert.deepEqual(await push.command('SUBS:SAMP 0,"din",0.0001'), []);
        const other = await connect(bb3);
        assert.deepEqual(await other.command("SUBS:LOG 3"), []);
        const logFrom = other.frames.length;
        push.close();
        await waitFor(() => other.frames.slice(logFrom).some(([type, payload]) => type === FRAME_LOG && HISTORY.test(JSON.parse(payload.toString("utf8")).msg ?? "")), "the sampler back at 1 ms with the end of the connection");
        other.close();
    } finally {
        push.close();
    }
});

test("bb3 fields: SUBS:SAMP errors of the slot 0", options, async bb3 => {
    const push = await connect(bb3);
    try {
        assert.deepEqual(await push.command('SUBS:SAMP 0,"nope",0.001'), [SCPI_ERROR_ILLEGAL_PARAMETER_VALUE]);
        assert.deepEqual(await push.command('SUBS:SAMP -1,"din",0.001'), [SCPI_ERROR_DATA_OUT_OF_RANGE]);
        assert.deepEqual(await push.command('SUBS:SAMP 6,"din",0.001'), [SCPI_ERROR_DATA_OUT_OF_RANGE]);
        assert.deepEqual(await push.command('SUBS:SAMP? 0,"nope"'), [SCPI_ERROR_ILLEGAL_PARAMETER_VALUE]);
    } finally {
        push.close();
    }
});
