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

// The times of the push port samples (FRAME_SAMPLES_TIME, push_protocol.h):
// the position of each subscribed stream at the sync pulses BB3+ makes while
// there are subscriptions of the modules, and the BB3+ time of each pulse.
//
// Two test signals of 100 Hz of real time: the din of BB3+ itself counts
// (BB3PLUS_TEST_DIN_HZ), AIN1 of the MIO168+ is a sine (MIO168PLUS_TEST_SINE_HZ,
// 10 V + 5 V, the din of the MIO168+ is read once per millisecond), and the
// ADC clock of the MIO168+ runs 2000 ppm fast (MIO168PLUS_ADC_PPM): its
// readings come faster than its nominal period says. Placed by the times, the
// rising crossings of the sine keep their phase to the steps of the counter;
// placed by the nominal period they would drift by 2 ms a second.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { PushClient } from "../lib/push.mjs";

const FRAME_SAMPLES = 7;
const FRAME_SAMPLES_TIME = 10;
const SAMPLES_TIME_SIZE = 20;

const SIGNAL_HZ = 100;
const SINE_MIDDLE = 10;
const MIO168PLUS_PPM = 2000;
// the readings per second of the MIO168+ while nothing asks for more
const MIO168PLUS_RATE = 16000;
const BB3_PERIOD = 1e-5;

const options = {
    slots: { 1: "dcp405plus", 2: "mio168plus" },
    simOnly: true,
    timeout: 120000,
    env: {
        BB3PLUS_TEST_DIN_HZ: String(SIGNAL_HZ),
        MIO168PLUS_TEST_SINE_HZ: String(SIGNAL_HZ),
        MIO168PLUS_ADC_PPM: String(MIO168PLUS_PPM)
    }
};

async function connect(bb3) {
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    assert.deepEqual(await push.command("SUBS:FIEL 100"), []);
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

// the FRAME_SAMPLES of the field: { generation, seq, period, values }
function samples(push, slot, field, from = 0) {
    const result = [];
    for (const [type, payload] of push.frames.slice(from)) {
        if (type !== FRAME_SAMPLES || payload[0] !== slot || payload.readUInt16LE(1) !== field) {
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

// the FRAME_SAMPLES_TIME of the field: { generation, time, sample }
function times(push, slot, field, from = 0) {
    const result = [];
    for (const [type, payload] of push.frames.slice(from)) {
        if (type !== FRAME_SAMPLES_TIME) {
            continue;
        }
        assert.equal(payload.length, SAMPLES_TIME_SIZE);
        if (payload[0] !== slot || payload.readUInt16LE(1) !== field) {
            continue;
        }
        result.push({ generation: payload[3], time: payload.readDoubleLE(4), sample: payload.readDoubleLE(12) });
    }
    return result;
}

// The BB3+ time of a position in the samples: on the line through the two
// times around it, outside them on the line through the nearest two.
function timeAt(points, position) {
    let i = 1;
    while (i < points.length - 1 && points[i].sample < position) {
        i++;
    }
    const a = points[i - 1];
    const b = points[i];
    return a.time + ((position - a.sample) * (b.time - a.time)) / (b.sample - a.sample);
}

// the positions where the counter steps (the boundary between the samples
// k - 1 and k is the position k), the samples of one generation
function stepPositions(frames) {
    const steps = [];
    let previous;
    let previousSeq;
    for (const frame of frames) {
        frame.values.forEach((value, i) => {
            const seq = frame.seq + i;
            if (previous !== undefined && previousSeq === seq - 1 && value !== previous) {
                steps.push(seq);
            }
            previous = value;
            previousSeq = seq;
        });
    }
    return steps;
}

// the positions where the sine rises through its middle, the samples of one
// generation: between the samples k - 1 and k, linear, a sample n at n + 0.5
function risingPositions(frames) {
    const crossings = [];
    let previous;
    let previousSeq;
    for (const frame of frames) {
        frame.values.forEach((value, i) => {
            const seq = frame.seq + i;
            if (previous !== undefined && previousSeq === seq - 1 && previous < SINE_MIDDLE && value >= SINE_MIDDLE) {
                crossings.push(seq - 1 + (SINE_MIDDLE - previous) / (value - previous) + 0.5);
            }
            previous = value;
            previousSeq = seq;
        });
    }
    return crossings;
}

// the remainder of x, period: -period / 2 to period / 2
function wrap(x, period) {
    return x - period * Math.round(x / period);
}

test("push samples time: the sine of the MIO168+ keeps its phase to the BB3+ counter", options, async bb3 => {
    const push = await connect(bb3);
    try {
        const ain1 = await fieldIndex(push, 2, "ain[0].value");
        await push.command(`SUBS:SAMP 2,"ain[0].value",${1 / MIO168PLUS_RATE}`);
        await push.command(`SUBS:SAMP 0,"din",${BB3_PERIOD}`);
        await sleep(1500);
        const from = push.frames.length;
        await sleep(5000);
        await push.command("SUBS:CLE");

        const mioFrames = samples(push, 2, ain1, from);
        const bb3Frames = samples(push, 0, 0, from);
        assert.ok(mioFrames.length > 0 && bb3Frames.length > 0, "no samples");
        const mioGeneration = mioFrames[0].generation;
        const bb3Generation = bb3Frames[0].generation;
        assert.ok(mioFrames.every(frame => frame.generation === mioGeneration), "one generation of the MIO168+ AIN1");
        assert.ok(bb3Frames.every(frame => frame.generation === bb3Generation), "one generation of the BB3+ din");

        const mioTimes = times(push, 2, ain1).filter(point => point.generation === mioGeneration);
        const bb3Times = times(push, 0, 0).filter(point => point.generation === bb3Generation);
        // a pulse every second, the first ones sooner
        assert.ok(mioTimes.length >= 5, `${mioTimes.length} times of the MIO168+ AIN1`);
        assert.ok(bb3Times.length >= 5, `${bb3Times.length} times of the BB3+ din`);

        // the same pulses: the BB3+ times of both are the same
        const bb3TimeSet = new Set(bb3Times.map(point => point.time));
        const common = mioTimes.filter(point => bb3TimeSet.has(point.time));
        assert.ok(common.length >= mioTimes.length - 1, `${common.length} of ${mioTimes.length} pulses in both`);

        // seconds per sample between the pulses: the MIO168+ readings come at
        // its fast clock, the BB3+ readings at the period
        for (const [points, period] of [
            [mioTimes, 1 / (MIO168PLUS_RATE * (1 + MIO168PLUS_PPM * 1e-6))],
            [bb3Times, BB3_PERIOD]
        ]) {
            for (let i = 1; i < points.length; i++) {
                const a = points[i - 1];
                const b = points[i];
                if (b.time - a.time < 0.5) {
                    continue;
                }
                const slope = (b.time - a.time) / (b.sample - a.sample);
                assert.ok(Math.abs(slope / period - 1) < 2e-4, `seconds per sample ${slope}, expected ${period}`);
            }
        }

        // the phase of the sine against the steps of the counter: the same all
        // the time (within the time of the pulses)
        const signalPeriod = 1 / SIGNAL_HZ;
        const bb3Steps = stepPositions(bb3Frames).map(position => timeAt(bb3Times, position));
        const mioPositions = risingPositions(mioFrames);
        const mioCrossings = mioPositions.map(position => timeAt(mioTimes, position));
        assert.ok(mioCrossings.length >= 400 && bb3Steps.length >= 400,
            `MIO168+ crossings ${mioCrossings.length}, BB3+ steps ${bb3Steps.length}`);
        const bb3Phases = bb3Steps.map(time => wrap(time - bb3Steps[0], signalPeriod));
        const bb3Spread = Math.max(...bb3Phases) - Math.min(...bb3Phases);
        assert.ok(bb3Spread < 2e-5, `the BB3+ counter moved ${(bb3Spread * 1e3).toFixed(4)} ms`);
        // around the first one (the phase can be near the wrap)
        const phases = mioCrossings.map(time => wrap(time - bb3Steps[0], signalPeriod));
        const relative = phases.map(phase => wrap(phase - phases[0], signalPeriod));
        const spread = Math.max(...relative) - Math.min(...relative);
        assert.ok(spread < 1e-4, `the phase moved ${(spread * 1e3).toFixed(4)} ms`);

        // with the nominal period of the MIO168+ it would have moved
        const nominal = mioPositions.map(position => mioCrossings[0] + (position - mioPositions[0]) * mioFrames[0].period);
        const nominalRelative = nominal.map(time => wrap(time - mioCrossings[0], signalPeriod));
        const nominalSpread = Math.max(...nominalRelative) - Math.min(...nominalRelative);
        assert.ok(nominalSpread > 5e-3, `nominal period: the phase moved only ${(nominalSpread * 1e3).toFixed(3)} ms`);
    } finally {
        push.close();
    }
});

test("push samples time: a new generation gets its time soon", options, async bb3 => {
    const push = await connect(bb3);
    try {
        const mioDin = await fieldIndex(push, 2, "din");
        await push.command(`SUBS:SAMP 2,"din",${1 / MIO168PLUS_RATE}`);
        await sleep(1500);

        // another period: a new averaging, a new generation
        const from = push.frames.length;
        await push.command(`SUBS:SAMP 2,"din",${4 / MIO168PLUS_RATE}`);
        let generation;
        let point;
        for (let i = 0; i < 40 && !point; i++) {
            await sleep(25);
            const frames = samples(push, 2, mioDin, from);
            if (frames.length > 0) {
                generation = frames.at(-1).generation;
                point = times(push, 2, mioDin, from).find(point => point.generation === generation);
            }
        }
        assert.ok(point, "no time of the new generation in 1 s");
        // in the samples of the new period: its readings by 4
        const frames = samples(push, 2, mioDin, from).filter(frame => frame.generation === generation);
        const newest = frames.at(-1).seq + frames.at(-1).values.length;
        assert.ok(Math.abs(point.sample - newest) < 0.5 * (MIO168PLUS_RATE / 4), `position ${point.sample}, newest sample ${newest}`);
    } finally {
        push.close();
    }
});

// without modules no sync pulses (only BB3+ itself: one source)
test("push samples time: only BB3+ itself, no times", { ...options, slots: {} }, async bb3 => {
    const push = await connect(bb3);
    try {
        await push.command(`SUBS:SAMP 0,"din",${BB3_PERIOD}`);
        await sleep(2500);
        assert.ok(samples(push, 0, 0).length > 0, "no samples");
        assert.deepEqual(times(push, 0, 0), []);
    } finally {
        push.close();
    }
});
