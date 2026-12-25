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

// The analog and digital inputs of the BIO2210 turned on and off (module-bio2210 ain.c, din.c).
// The analog inputs that are on share one ADC: one alone is read 31250 times per second, more of
// them 3200 times per second together. The simulator connects DOUT1 .. DOUT7 to DIN1 .. DIN7.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { PushClient } from "../lib/push.mjs";

const slots = { 2: "bio2210" };

const FRAME_SAMPLES = 7;

// AIN1: 5 V around 10 V, above half of the sample rate of eight inputs
const SINE_HZ = 3000;
const env = { BIO2210_TEST_SINE_HZ: `${SINE_HZ}` };

test("bio2210 analog inputs on and off", { slots }, async bb3 => {
    assert.equal(await bb3.query("INP? (@203:210)"), "1,1,1,1,1,1,1,1");
    assert.equal(await bb3.queryFloat("SENS:SRAT?"), 400);
    await bb3.write("INP OFF,(@204,206:210)");
    assert.equal(await bb3.query("INP? (@203:210)"), "1,0,1,0,0,0,0,0");
    assert.equal(await bb3.queryFloat("SENS:SRAT?"), 1600);
    await sleep(200);
    const [ain1, ain2, ain3] = (await bb3.query("MEAS:VOLT? (@203:205)")).split(",").map(parseFloat);
    assertNear(ain1, 24, { abs: 0.05 });
    assert.ok(Number.isNaN(ain2), `${ain2}`);
    assertNear(ain3, 0, { abs: 0.01 });

    // the selected channel, the settings of an input are kept while it is off
    await bb3.write("SENS:NPLC 5,(@205)");
    await bb3.write("INST:SEL (@205)");
    await bb3.write("INP OFF");
    assert.equal(await bb3.query("INP?"), "0");
    assert.equal(await bb3.queryFloat("SENS:SRAT?"), 31250);
    await bb3.write("INP OFF,(@203)");
    assert.equal(await bb3.queryFloat("SENS:SRAT?"), 31250);
    // the module is still read and has no fault, a whole second is measured
    await sleep(1500);
    assert.equal(await bb3.query("DIAG:MOD:STAT?"), "0,0");
    await bb3.write("INP ON,(@205)");
    assert.equal(await bb3.queryFloat("SENS:NPLC? (@205)"), 5);
    await sleep(200);
    assertNear(await bb3.queryFloat("MEAS:VOLT? (@205)"), 0, { abs: 0.01 });

    await bb3.expectError("INP OFF,(@202)", -241);
    await bb3.expectError("INP? (@211)", -241);
    await bb3.write("*RST");
    assert.equal(await bb3.query("INP? (@203:210)"), "1,1,1,1,1,1,1,1");
});

test("bio2210 digital inputs on and off", { slots }, async bb3 => {
    await bb3.write("INST:SEL (@202)");
    await bb3.write("SOUR:DIG:DATA 127");
    await bb3.expectError("INP:DIG 1,OFF", -241);
    await bb3.write("INST:SEL (@201)");
    assert.equal(await bb3.queryInt("MEAS:DIG?"), 127);
    await bb3.write("INP:DIG 3,OFF");
    await bb3.write("INP:DIG 7,OFF");
    assert.equal(await bb3.query("INP:DIG? 3"), "0");
    assert.equal(await bb3.query("INP:DIG? 4"), "1");
    assert.equal(await bb3.queryInt("MEAS:DIG?"), 127 - 4 - 64);
    await bb3.write("INP:DIG 3,ON");
    assert.equal(await bb3.queryInt("MEAS:DIG?"), 127 - 64);
    await bb3.expectError("INP:DIG 9,OFF", -224);
    await bb3.expectError("INP:DIG? 0", -224);
    await bb3.write("*RST");
    await bb3.write("INST:SEL (@201)");
    assert.equal(await bb3.query("INP:DIG? 7"), "1");
});

test("bio2210 calibration of an analog input that is off", { slots, simOnly: true }, async bb3 => {
    await bb3.write("INP OFF,(@203:210)");
    await bb3.write("INST:SEL (@208)");
    await bb3.write('CAL ON,"eezbb3"');
    assert.equal(await bb3.query("INP? (@207:209)"), "0,1,0");
    await bb3.write('CAL OFF,"eezbb3"');
    assert.equal(await bb3.query("INP? (@207:209)"), "0,0,0");
});

// The samples of the fields in the frames from the index on: { period, values } by the
// field name, the values without a gap.
function getSamples(push, fields, from) {
    const result = {};
    for (const [type, payload] of push.frames.slice(from)) {
        const field = type === FRAME_SAMPLES && payload[0] === 2 && fields.find(f => f.index === payload.readUInt16LE(1));
        if (!field) {
            continue;
        }
        const seq = payload.readUInt32LE(4);
        const samples = (result[field.name] ??= { period: payload.readFloatLE(8), first: seq, values: [] });
        assertNear(payload.readFloatLE(8), samples.period, { abs: 1e-9 });
        assert.equal(seq, samples.first + samples.values.length, `${field.name}: samples are missing`);
        for (let i = 0; i < payload.readUInt32LE(12); i++) {
            samples.values.push(payload.readFloatLE(16 + 4 * i));
        }
    }
    return result;
}

test("bio2210 sample rate by the analog inputs that are on", { slots, env, simOnly: true }, async bb3 => {
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        await push.command("SUBS:FIEL 100");
        let catalog;
        for (let i = 0; i < 100 && !catalog; i++) {
            await sleep(50);
            catalog = push.catalogs(2).findLast(c => c.state === "ok");
        }
        const names = ["ain[0].value", "ain[1].value", "din"];
        const fields = catalog.fields.filter(field => names.includes(field.name));
        assert.equal(fields.length, 3);
        for (const name of names) {
            await push.command(`SUBS:SAMP 2,"${name}",${1 / 31250}`);
        }

        const receive = async () => {
            await sleep(500);
            const from = push.frames.length;
            await sleep(1000);
            return getSamples(push, fields, from);
        };

        // eight inputs, then two
        let samples = await receive();
        names.forEach(name => assertNear(samples[name].period, 1 / 400, { abs: 1e-8 }));
        await bb3.write("INP OFF,(@205:210)");
        samples = await receive();
        names.forEach(name => assertNear(samples[name].period, 1 / 1600, { abs: 1e-8 }));

        // only AIN1: the sine is as it is
        await bb3.write("INP OFF,(@204)");
        samples = await receive();
        assert.deepEqual(Object.keys(samples).sort(), ["ain[0].value", "din"]);
        const { period, values } = samples["ain[0].value"];
        assertNear(period, 1 / 31250, { abs: 1e-9 });
        assertNear(samples.din.period, 1 / 31250, { abs: 1e-9 });
        assertNear(values.length, 31250, { abs: 6000 });
        // whole periods of the sine: 125 readings are 12 of them
        const count = 125 * Math.floor(values.length / 125);
        let re = 0;
        let im = 0;
        let sum = 0;
        for (let i = 0; i < count; i++) {
            const angle = 2 * Math.PI * SINE_HZ * i * period;
            re += values[i] * Math.cos(angle);
            im += values[i] * Math.sin(angle);
            sum += values[i];
        }
        assertNear((2 * Math.hypot(re, im)) / count, 5, { abs: 0.02 });
        assertNear(sum / count, 10, { abs: 0.02 });

        // on again
        await bb3.write("INP ON,(@203:210)");
        samples = await receive();
        names.forEach(name => assertNear(samples[name].period, 1 / 400, { abs: 1e-8 }));
    } finally {
        push.close();
    }
});

test("bio2210 a recording starts at the rate the inputs have", { slots, env, simOnly: true }, async bb3 => {
    // the YT history
    await sleep(2000);
    await bb3.write("SENS:DLOG:CLE");
    await bb3.write('SENS:DLOG:ITEM1 "AIN1",(@203)');
    await bb3.write(`SENS:DLOG:PER ${1 / 31250}`);
    await bb3.write("SENS:DLOG:TIME 1");
    const started = Date.now();
    await bb3.write("INIT:DLOG");
    let recording;
    do {
        await sleep(50);
        recording = (await bb3.query("SENS:HIST:REC:CAT?")).split(",");
        assert.ok(Date.now() - started < 10000, recording.join());
    } while (!(parseFloat(recording[3]) > 0));
    // BB3+ knows that the samples don't get faster, it doesn't wait for that (3 s)
    assert.ok(Date.now() - started < 2000, `${Date.now() - started} ms`);
});
