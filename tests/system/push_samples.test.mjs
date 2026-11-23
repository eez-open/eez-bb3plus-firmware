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

// The push port samples (FRAME_SAMPLES) at the period of the subscription:
// the average of the readings in blocks of n readings, the reading nearest to
// the middle of the block for a bit field, every reading if the module doesn't
// read faster, and a new generation when n changes. A second connection
// subscribed at the reading rate of the module gets every reading, the
// samples of the first are checked against them.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { PushClient } from "../lib/push.mjs";

const FRAME_SAMPLES = 7;

// test signals of the module simulators, the readings of a block differ:
// U_mon and AIN1 a 37 Hz sine, DIN a counter at 1 kHz (16 readings per step
// at 16 kSPS, so the readings next to the middle of a block can differ)
const options = {
    slots: { 1: "dcp405plus", 2: "mio168plus" },
    simOnly: true,
    env: { DCP405PLUS_TEST_SINE_HZ: "37", MIO168PLUS_TEST_SINE_HZ: "37", MIO168PLUS_TEST_DIN_HZ: "1000" }
};

// the readings per second of the modules while nothing asks for more
const DCP405PLUS_RATE = 1000;
const MIO168PLUS_RATE = 16000;

// the FRAME_SAMPLES of the field: { generation, seq, period, values }
function samples(push, slot, fieldIndex, from = 0) {
    const result = [];
    for (const [type, payload] of push.frames.slice(from)) {
        if (type !== FRAME_SAMPLES || payload[0] !== slot || payload.readUInt16LE(1) !== fieldIndex) {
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

async function connect(bb3) {
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    await push.command("SUBS:FIEL 100");
    return push;
}

async function fieldIndex(push, slot, name) {
    for (let i = 0; i < 100; i++) {
        const catalog = push.catalogs(slot).findLast(catalog => catalog.state === "ok");
        if (catalog) {
            return catalog.fields.find(field => field.name === name).index;
        }
        await sleep(50);
    }
    assert.fail(`no catalog of slot ${slot}`);
}

// Every sample of the averaging connection that has all its readings in the
// readings connection: the average of the readings (or, for a bit field, the
// reading nearest to the middle of the block).
function checkBlocks(averaged, readings, n, bits) {
    assert.ok(new Set(readings.values()).size >= 10, "the readings don't change");
    assert.ok(new Set(averaged.values()).size >= 10, "the samples don't change");
    let checked = 0;
    for (const [seq, value] of averaged) {
        const block = [];
        for (let i = 0; i < n; i++) {
            block.push(readings.get(seq * n + i));
        }
        if (block.some(reading => reading === undefined)) {
            continue;
        }
        const expected = bits ? block[Math.floor((n - 1) / 2)] : block.reduce((sum, reading) => sum + reading, 0) / n;
        assert.ok(Math.abs(value - expected) <= 1e-5 * Math.max(1, Math.abs(expected)), `sample ${seq}: ${value}, expected ${expected}`);
        checked++;
    }
    return checked;
}

test("push samples: 100 SPS from 1 kSPS readings are the averages of 10 readings", options, async bb3 => {
    const averaging = await connect(bb3);
    const all = await connect(bb3);
    try {
        const field = await fieldIndex(averaging, 1, "u.mon");
        await averaging.command('SUBS:SAMP 1,"u.mon",0.01');
        await all.command(`SUBS:SAMP 1,"u.mon",${1 / DCP405PLUS_RATE}`);
        await sleep(500);
        const from = averaging.frames.length;
        const allFrom = all.frames.length;
        await sleep(2000);

        const frames = samples(averaging, 1, field, from);
        assert.ok(frames.length > 0, "no samples");
        for (const frame of frames) {
            assert.ok(Math.abs(frame.period - 10 / DCP405PLUS_RATE) < 1e-6, `period ${frame.period}`);
        }
        const count = frames.reduce((sum, frame) => sum + frame.values.length, 0);
        assert.ok(count >= 150 && count <= 250, `${count} samples in 2 s`);

        const allFrames = samples(all, 1, field, allFrom);
        for (const frame of allFrames) {
            assert.ok(Math.abs(frame.period - 1 / DCP405PLUS_RATE) < 1e-7, `every reading: period ${frame.period}`);
        }
        const checked = checkBlocks(bySeq(frames), bySeq(allFrames), 10, false);
        assert.ok(checked > 100, `${checked} samples checked`);
    } finally {
        averaging.close();
        all.close();
    }
});

test("push samples: a bit field gets the reading in the middle of the block", options, async bb3 => {
    const averaging = await connect(bb3);
    const all = await connect(bb3);
    try {
        const field = await fieldIndex(averaging, 2, "din");
        await averaging.command('SUBS:SAMP 2,"din",0.01');
        await all.command(`SUBS:SAMP 2,"din",${1 / MIO168PLUS_RATE}`);
        await sleep(500);
        const from = averaging.frames.length;
        const allFrom = all.frames.length;
        await sleep(1000);

        const n = (MIO168PLUS_RATE / 100) | 0;
        const frames = samples(averaging, 2, field, from);
        assert.ok(frames.length > 0, "no samples");
        for (const frame of frames) {
            assert.ok(Math.abs(frame.period - n / MIO168PLUS_RATE) < 1e-6, `period ${frame.period}`);
        }
        const checked = checkBlocks(bySeq(frames), bySeq(samples(all, 2, field, allFrom)), n, true);
        assert.ok(checked > 50, `${checked} samples checked`);
    } finally {
        averaging.close();
        all.close();
    }
});

test("push samples: every reading when the module doesn't read faster, a new generation when n changes", options, async bb3 => {
    const push = await connect(bb3);
    try {
        const field = await fieldIndex(push, 2, "ain[0].value");

        // 10 kSPS from 16 kSPS readings: every reading
        await push.command('SUBS:SAMP 2,"ain[0].value",0.0001');
        await sleep(500);
        let from = push.frames.length;
        await sleep(300);
        let frames = samples(push, 2, field, from);
        assert.ok(frames.length > 0, "no samples");
        assert.ok(Math.abs(frames.at(-1).period - 1 / MIO168PLUS_RATE) < 1e-8, `period ${frames.at(-1).period}`);
        const first = frames.at(-1).generation;

        // 1 kSPS: 16 readings, a new generation
        await push.command('SUBS:SAMP 2,"ain[0].value",0.001');
        await sleep(300);
        from = push.frames.length;
        await sleep(300);
        frames = samples(push, 2, field, from);
        assert.ok(frames.length > 0, "no samples");
        assert.ok(Math.abs(frames.at(-1).period - 16 / MIO168PLUS_RATE) < 1e-7, `period ${frames.at(-1).period}`);
        const second = frames.at(-1).generation;
        assert.notEqual(second, first);

        // a period with the same n: the same generation, the sample numbers go on
        await push.command('SUBS:SAMP 2,"ain[0].value",0.00105');
        await sleep(300);
        from = push.frames.length;
        await sleep(300);
        frames = samples(push, 2, field, from);
        assert.ok(frames.length > 0, "no samples");
        assert.equal(frames.at(-1).generation, second);
        for (let i = 1; i < frames.length; i++) {
            assert.equal(frames[i].seq, frames[i - 1].seq + frames[i - 1].values.length, "consecutive samples");
        }

        // a new subscription after the end of one: a new generation
        await push.command('SUBS:SAMP 2,"ain[0].value",0');
        await push.command('SUBS:SAMP 2,"ain[0].value",0.001');
        await sleep(300);
        from = push.frames.length;
        await sleep(300);
        frames = samples(push, 2, field, from);
        assert.ok(frames.length > 0, "no samples");
        assert.notEqual(frames.at(-1).generation, second);
    } finally {
        push.close();
    }
});

// The Demo PSU keeps its readings with bb3-readings.c (bb3_readings_push with
// each reading, the conversion set once): 12 V on the 10 ohm load of the
// simulation.
test("push samples: the readings a module keeps with bb3-readings", { slots: { 1: "demo-psu" }, simOnly: true }, async bb3 => {
    const DEMO_PSU_RATE = 10000;

    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 12");
    await bb3.write("CURR 2");
    await bb3.write("OUTP ON");

    const push = await connect(bb3);
    try {
        const expected = { "u.mon": 12, "i.mon": 1.2 };
        const fields = {};
        for (const name of ["u.mon", "i.mon", "din"]) {
            fields[name] = await fieldIndex(push, 1, name);
            await push.command(`SUBS:SAMP 1,"${name}",${1 / DEMO_PSU_RATE}`);
        }
        await sleep(500);
        const from = push.frames.length;
        await sleep(1000);

        for (const name of ["u.mon", "i.mon"]) {
            const frames = samples(push, 1, fields[name], from);
            const values = frames.flatMap(frame => frame.values);
            assert.ok(values.length > DEMO_PSU_RATE / 2, `${name}: ${values.length} samples in 1 s`);
            for (const frame of frames) {
                assert.ok(Math.abs(frame.period - 1 / DEMO_PSU_RATE) < 1e-8, `${name}: period ${frame.period}`);
            }
            for (const value of values) {
                assert.ok(Math.abs(value - expected[name]) < 1e-3 * expected[name], `${name}: ${value}`);
            }
        }

        // the pins count up every 1000 readings
        const pins = samples(push, 1, fields.din, from).flatMap(frame => frame.values);
        assert.ok(pins.length > DEMO_PSU_RATE / 2, `din: ${pins.length} samples in 1 s`);
        assert.ok(pins.every(value => Number.isInteger(value) && value >= 0 && value <= 15), "din: not the pin states");
        assert.ok(new Set(pins).size >= 5, "din: the pins don't change");
    } finally {
        push.close();
    }
});
