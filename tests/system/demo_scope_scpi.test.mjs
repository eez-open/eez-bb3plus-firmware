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

// The Demo Scope (modules/module-demo-scope) in its default configuration: 2
// channels, 50 MSa/s, 12 bits, 16 MB (4 M samples per channel with both
// channels on), and the last test in another one: 4 channels, 100 MSa/s, 8
// bits, 64 MB. Its simulator has a signal at each input, through a 10x probe:
// IN1 a sine of 1 kHz, 3 Vpp, IN2 a square of 1 kHz from 0 to 2 V. The
// traces come from DEBUg:MODule:TRACe? (what the ScopeChart widget draws).

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { REPO_ROOT, assertNear, test } from "../lib/bb3test.mjs";

const slots = { 1: "demo-scope" };
const options = { slots, simOnly: true };

// The commands of the module are known when BB3+ has read its metadata: wait
// until it answers
async function waitReady(bb3) {
    for (let i = 0; ; i++) {
        try {
            await bb3.query("ACQ:SRAT?");
            return;
        } catch (err) {
            if (i == 50) {
                throw err;
            }
        }
        await sleep(200);
    }
}

// The trace of a channel: { capture, points: [[min, max], ...] } in 1/1000 of
// a division from the middle of the screen
async function trace(bb3, channel) {
    const values = (await bb3.query(`DEBU:MOD:TRAC? 1,"ch[${channel}].trace"`)).split(",").map(Number);
    const points = [];
    for (let i = 0; i < values[1]; i++) {
        points.push([values[2 + 2 * i], values[3 + 2 * i]]);
    }
    return { capture: values[0], points };
}

// The trace of a capture that starts after now: settings changed before
// apply to it
async function freshTrace(bb3, channel = 0, timeout = 5000) {
    const after = (await trace(bb3, channel)).capture;
    const start = Date.now();
    let skipped = false;
    for (;;) {
        const t = await trace(bb3, channel);
        if (t.capture > after) {
            // the capture in progress could have started before the change
            if (skipped || t.capture > after + 1) {
                return t;
            }
            skipped = true;
            const next = t.capture;
            for (;;) {
                const u = await trace(bb3, channel);
                if (u.capture > next) {
                    return u;
                }
                if (Date.now() - start > timeout) {
                    throw new Error(`no capture after ${next} in ${timeout} ms`);
                }
                await sleep(20);
            }
        }
        if (Date.now() - start > timeout) {
            throw new Error(`no capture after ${after} in ${timeout} ms`);
        }
        await sleep(20);
    }
}

const middle = point => (point[0] + point[1]) / 2;

async function measure(bb3, item, channel = 1) {
    return bb3.queryFloat(`MEAS:ITEM? ${item},CH${channel}`);
}

test("demo scope defaults: 2 channels, 50 MSa/s, the record of the screen", options, async bb3 => {
    await waitReady(bb3);
    assert.equal(await bb3.query("ACQ:MDEP?"), "AUTO");
    assertNear(await bb3.queryFloat("TIM:SCAL?"), 500e-6);
    assertNear(await bb3.queryFloat("ACQ:SRAT?"), 50e6);
    // 5 ms at 50 MSa/s and 8 samples on each side
    assert.equal(await bb3.queryInt("ACQ:POIN?"), 250016);
    assert.equal(await bb3.query("CHAN1:DISP?"), "1");
    assert.equal(await bb3.query("CHAN2:DISP?"), "1");
    assertNear(await bb3.queryFloat("CHAN1:SCAL?"), 1);
    assertNear(await bb3.queryFloat("CHAN1:PROB?"), 10);
    assert.equal(await bb3.query("CHAN1:COUP?"), "DC");
    assert.equal(await bb3.query("TRIG:SWE?"), "AUTO");
    assert.equal(await bb3.query("TRIG:EDG:SOUR?"), "CH1");
    assert.equal(await bb3.query("TRIG:EDG:SLOP?"), "POS");
    assert.equal(await bb3.query("ACQ:TYPE?"), "NORM");
    assert.equal(await bb3.queryInt("ACQ:AVER?"), 16);
    // the channels the scope doesn't have
    await bb3.expectError("CHAN3:DISP ON", -114);
    await bb3.expectError("TRIG:EDG:SOUR CH3", -241);
    await bb3.expectError("MEAS:ITEM? VPP,CH3", -241);
    await bb3.expectError("WAV:SOUR CH4", -241);
});

test("demo scope measures the signals of the inputs", options, async bb3 => {
    await waitReady(bb3);
    await freshTrace(bb3);
    assertNear(await measure(bb3, "FREQ"), 1000, { rel: 0.002 });
    assertNear(await measure(bb3, "PER"), 1e-3, { rel: 0.002 });
    assertNear(await measure(bb3, "VPP"), 3, { abs: 0.1 });
    assertNear(await measure(bb3, "VRMS"), 3 / 2 / Math.SQRT2, { abs: 0.02 });
    assertNear(await measure(bb3, "VAVG"), 0, { abs: 0.02 });

    assertNear(await measure(bb3, "FREQ", 2), 1000, { rel: 0.002 });
    assertNear(await measure(bb3, "VMAX", 2), 2, { abs: 0.05 });
    assertNear(await measure(bb3, "VMIN", 2), 0, { abs: 0.05 });
    assertNear(await measure(bb3, "VTOP", 2), 2, { abs: 0.05 });
    assertNear(await measure(bb3, "VBAS", 2), 0, { abs: 0.05 });
    assertNear(await measure(bb3, "VAVG", 2), 1, { abs: 0.02 });
    assertNear(await measure(bb3, "PDUT", 2), 50, { abs: 1 });
    assertNear(await measure(bb3, "PWID", 2), 0.5e-3, { rel: 0.01 });

    // a channel that is off has no measurements
    await bb3.write("CHAN2:DISP OFF");
    await freshTrace(bb3);
    assert.equal(await measure(bb3, "VPP", 2), 9.9e37);

    // the simulator changes the signal
    await bb3.write("SIMU:INP1:FREQ 5000");
    await bb3.write("SIMU:INP1:AMPL 1");
    await freshTrace(bb3);
    assertNear(await measure(bb3, "FREQ"), 5000, { rel: 0.002 });
    assertNear(await measure(bb3, "VPP"), 1, { abs: 0.05 });
});

test("demo scope trace: the trigger point in the middle of the screen", options, async bb3 => {
    await waitReady(bb3);
    let t = await freshTrace(bb3);
    assert.equal(t.points.length, 601);
    // 1.5 V at 1 V/div, the rising zero crossing of the sine at the trigger
    // point (the middle, point 300)
    const max = Math.max(...t.points.map(p => p[1]));
    const min = Math.min(...t.points.map(p => p[0]));
    assertNear(max, 1500, { abs: 60 });
    assertNear(min, -1500, { abs: 60 });
    assertNear(middle(t.points[300]), 0, { abs: 60 });
    assert.ok(middle(t.points[310]) > middle(t.points[290]), "rising at the trigger point");

    // the level and the slope
    await bb3.write("TRIG:EDG:LEV 1");
    await bb3.write("TRIG:EDG:SLOP NEG");
    t = await freshTrace(bb3);
    assertNear(middle(t.points[300]), 1000, { abs: 60 });
    assert.ok(middle(t.points[310]) < middle(t.points[290]), "falling at the trigger point");

    // the position moves the trigger point: 1 ms right is 2 divisions
    // (120 points) left of the middle
    await bb3.write("TRIG:EDG:LEV 0");
    await bb3.write("TRIG:EDG:SLOP POS");
    await bb3.write("TIM:OFFS 1E-3");
    assertNear(await bb3.queryFloat("TIM:OFFS?"), 1e-3);
    t = await freshTrace(bb3);
    assertNear(middle(t.points[180]), 0, { abs: 60 });
    assert.ok(middle(t.points[190]) > middle(t.points[170]));

    // the offset moves the trace: +2 V is 2 divisions up
    await bb3.write("TIM:OFFS 0");
    await bb3.write("CHAN1:OFFS 2");
    t = await freshTrace(bb3);
    assertNear(middle(t.points[300]), 2000, { abs: 60 });

    // inverted
    await bb3.write("CHAN1:OFFS 0");
    await bb3.write("CHAN1:INV ON");
    t = await freshTrace(bb3);
    assertNear(middle(t.points[300]), 0, { abs: 60 });
    assert.ok(middle(t.points[310]) > middle(t.points[290]), "the trigger sees the inverted signal");
});

test("demo scope timebase, scale, probe and offset limits", options, async bb3 => {
    await waitReady(bb3);
    // 1-2-5 steps, from the time of a sample to 50 s
    await bb3.write("TIM:SCAL 1.3E-3");
    assertNear(await bb3.queryFloat("TIM:SCAL?"), 1e-3);
    await bb3.write("TIM:SCAL 3.5E-6");
    assertNear(await bb3.queryFloat("TIM:SCAL?"), 5e-6);
    assertNear(await bb3.queryFloat("TIM:SCAL? MIN"), 20e-9);
    assertNear(await bb3.queryFloat("TIM:SCAL? MAX"), 50);
    await bb3.write("TIM:SCAL MIN");
    assertNear(await bb3.queryFloat("TIM:SCAL?"), 20e-9);
    await bb3.write("TIM:SCAL DEF");
    assertNear(await bb3.queryFloat("TIM:SCAL?"), 500e-6);

    // any volts per division (the fine adjustment), 1 mV to 10 V at the input
    // connector
    await bb3.write("CHAN1:SCAL 0.37");
    assertNear(await bb3.queryFloat("CHAN1:SCAL?"), 0.37);
    assertNear(await bb3.queryFloat("CHAN1:SCAL? MIN"), 0.01);
    assertNear(await bb3.queryFloat("CHAN1:SCAL? MAX"), 100);
    await bb3.expectError("CHAN1:SCAL 200", -222);

    // the probe keeps the trace where it is: the numbers change
    await bb3.write("CHAN1:SCAL 1");
    await bb3.write("CHAN1:OFFS 0.5");
    await bb3.write("CHAN1:PROB 1");
    assertNear(await bb3.queryFloat("CHAN1:PROB?"), 1);
    assertNear(await bb3.queryFloat("CHAN1:SCAL?"), 0.1);
    assertNear(await bb3.queryFloat("CHAN1:OFFS?"), 0.05);
    await bb3.expectError("CHAN1:PROB 5", -224);
    // the signal comes through a 10x probe, the scope counts with 1x
    await freshTrace(bb3);
    assertNear(await measure(bb3, "VPP"), 0.3, { abs: 0.01 });
    await bb3.write("CHAN1:PROB 10");

    // the offset: +-2 V at the input connector below 0.5 V/div, +-40 V from
    // it (times the probe)
    await bb3.write("CHAN1:SCAL 1");
    await bb3.write("CHAN1:OFFS 50");
    assertNear(await bb3.queryFloat("CHAN1:OFFS?"), 20);
    await bb3.write("CHAN1:SCAL 10");
    await bb3.write("CHAN1:OFFS 500");
    assertNear(await bb3.queryFloat("CHAN1:OFFS?"), 400);
    // a smaller scale makes the range smaller
    await bb3.write("CHAN1:SCAL 1");
    assertNear(await bb3.queryFloat("CHAN1:OFFS?"), 20);

    // the trigger level stays on the screen of the source
    await bb3.write("CHAN1:OFFS 0");
    await bb3.write("TRIG:EDG:LEV 10");
    assertNear(await bb3.queryFloat("TRIG:EDG:LEV?"), 4);
});

test("demo scope memory depth and sample rate", options, async bb3 => {
    await waitReady(bb3);
    // 1000 points for 5 ms: 200 kSa/s
    await bb3.write("ACQ:MDEP 1000");
    assert.equal(await bb3.queryInt("ACQ:MDEP?"), 1000);
    assert.equal(await bb3.queryInt("ACQ:POIN?"), 1000);
    assertNear(await bb3.queryFloat("ACQ:SRAT?"), 200e3);
    // 1 M points: the full rate, the screen in the middle of 20 ms
    await bb3.write("ACQ:MDEP 1E6");
    assert.equal(await bb3.queryInt("ACQ:POIN?"), 1000000);
    assertNear(await bb3.queryFloat("ACQ:SRAT?"), 50e6);
    await bb3.expectError("ACQ:MDEP 2000", -224);

    // MAX: the memory of a channel, 16 MB of 12-bit samples (2 bytes) is
    // 8 M samples, a half for each of the two channels
    await bb3.write("ACQ:MDEP MAX");
    assert.equal(await bb3.queryInt("ACQ:POIN?"), 4194304);
    await bb3.write("CHAN2:DISP OFF");
    assert.equal(await bb3.queryInt("ACQ:POIN?"), 8388608);
    // a peak detect sample is two numbers
    await bb3.write("ACQ:TYPE PEAK");
    assert.equal(await bb3.queryInt("ACQ:POIN?"), 4194304);

    // a slow timebase lowers the rate: 100 ms/div is 1 s on the screen
    await bb3.write("ACQ:TYPE NORM");
    await bb3.write("ACQ:MDEP AUTO");
    await bb3.write("TRIG:SWE NORM");
    await bb3.write("TIM:SCAL 0.1");
    const rate = await bb3.queryFloat("ACQ:SRAT?");
    assert.ok(rate <= 8388608, `the record fits: ${rate}`);
    assertNear(50e6 / rate, Math.round(50e6 / rate), { abs: 1e-6 });

    // the averages are a power of 2
    await bb3.expectError("ACQ:AVER 100", -224);
    await bb3.write("ACQ:AVER 64");
    assert.equal(await bb3.queryInt("ACQ:AVER?"), 64);
});

test("demo scope run, stop, single, normal sweep and force", options, async bb3 => {
    await waitReady(bb3);
    await freshTrace(bb3);
    assert.ok(["TRIG", "ARM", "READ"].includes(await bb3.query("ACQ:STAT?")));

    // stopped: no new captures (a complete record that is being processed
    // is the last capture)
    await bb3.write("STOP");
    assert.equal(await bb3.query("ACQ:STAT?"), "STOP");
    await sleep(300);
    const stopped = (await trace(bb3, 0)).capture;
    await sleep(500);
    assert.equal((await trace(bb3, 0)).capture, stopped);

    // single: one capture, then stop
    await bb3.write("SING");
    for (let i = 0; i < 50 && (await bb3.query("ACQ:STAT?")) != "STOP"; i++) {
        await sleep(50);
    }
    assert.equal(await bb3.query("ACQ:STAT?"), "STOP");
    assert.equal((await trace(bb3, 0)).capture, stopped + 1);
    await sleep(300);
    assert.equal((await trace(bb3, 0)).capture, stopped + 1);

    // normal sweep without a trigger (the level above the signal): it waits
    await bb3.write("TRIG:SWE NORM");
    await bb3.write("TRIG:EDG:LEV 3");
    await bb3.write("RUN");
    await sleep(500);
    assert.equal(await bb3.query("ACQ:STAT?"), "READ");
    const waiting = (await trace(bb3, 0)).capture;
    await sleep(300);
    assert.equal((await trace(bb3, 0)).capture, waiting);
    // a forced trigger
    await bb3.write("TFOR");
    await sleep(300);
    assert.ok((await trace(bb3, 0)).capture > waiting, "TFORce made a capture");

    // auto sweep: a capture without a trigger after a while
    await bb3.write("TRIG:SWE AUTO");
    await freshTrace(bb3);
    assert.equal(await bb3.query("ACQ:STAT?"), "AUTO");
});

test("demo scope waveform: the points of the screen and the samples of the record", options, async bb3 => {
    await waitReady(bb3);
    await freshTrace(bb3);
    // a capture in progress ends
    await bb3.write("STOP");
    await sleep(500);
    const t = await trace(bb3, 0);

    // the points of the screen as 16-bit numbers
    await bb3.write("WAV:SOUR CH1");
    await bb3.write("WAV:MODE NORM");
    await bb3.write("WAV:FORM WORD");
    let data = await bb3.queryBlock("WAV:DATA?");
    assert.equal(data.length, 601 * 2);
    for (const i of [0, 150, 300, 450, 600]) {
        assertNear(data.readInt16LE(2 * i), middle(t.points[i]), { abs: 2 });
    }
    // the preamble: format, type, points, count, x increment, x origin, x
    // reference, y increment, y origin, y reference
    let preamble = (await bb3.query("WAV:PRE?")).split(",").map(Number);
    assert.deepEqual(preamble.slice(0, 4), [1, 0, 601, 1]);
    assertNear(preamble[4], 5e-3 / 600);
    assertNear(preamble[5], -2.5e-3);
    assertNear(preamble[7], 1e-3);

    // in volts
    await bb3.write("WAV:FORM ASC");
    const volts = (await bb3.query("WAV:DATA?")).split(",").map(Number);
    assert.equal(volts.length, 601);
    assertNear(Math.max(...volts), 1.5, { abs: 0.06 });

    // the samples of the record (only while stopped): the trigger point is
    // at the time 0
    await bb3.write("WAV:MODE RAW");
    await bb3.write("WAV:FORM WORD");
    await bb3.write("WAV:STAR 1");
    await bb3.write("WAV:STOP 100000000");
    preamble = (await bb3.query("WAV:PRE?")).split(",").map(Number);
    assert.equal(preamble[1], 2);
    assert.equal(preamble[2], 8000, "at most 8000 numbers in one read");
    assertNear(preamble[4], 20e-9);
    const trigger = Math.round(-preamble[5] / preamble[4]);
    await bb3.write(`WAV:STAR ${trigger + 1 - 500}`);
    await bb3.write(`WAV:STOP ${trigger + 1 + 500}`);
    preamble = (await bb3.query("WAV:PRE?")).split(",").map(Number);
    data = await bb3.queryBlock("WAV:DATA?");
    assert.equal(data.length, 1001 * 2);
    const sampleVolts = i => (data.readInt16LE(2 * i) - preamble[8] - preamble[9]) * preamble[7];
    // 10 us around the zero crossing of a 1 kHz, 1.5 V sine: +-94 mV
    assertNear(sampleVolts(500), 0, { abs: 0.03 });
    assertNear(sampleVolts(1000), 1.5 * Math.sin((2 * Math.PI * 1000 * 500) / 50e6), { abs: 0.03 });
    assertNear(sampleVolts(0), -1.5 * Math.sin((2 * Math.PI * 1000 * 500) / 50e6), { abs: 0.03 });

    // RAW needs a stopped scope
    await bb3.write("RUN");
    await bb3.expectError("WAV:DATA?", -221);
});

test("demo scope acquire modes: average and high resolution reduce the noise, peak detect catches a glitch", options, async bb3 => {
    await waitReady(bb3);
    await bb3.write("SIMU:INP1:NOIS 0.1");

    async function vpp() {
        await freshTrace(bb3);
        let sum = 0;
        for (let i = 0; i < 3; i++) {
            await freshTrace(bb3);
            sum += await measure(bb3, "VPP");
        }
        return sum / 3;
    }

    const normal = await vpp();
    assert.ok(normal > 3.4, `the noise in NORMal: ${normal}`);
    await bb3.write("ACQ:AVER 64");
    await bb3.write("ACQ:TYPE AVER");
    // the average of 64 captures
    for (let i = 0; i < 64; i++) {
        await freshTrace(bb3);
    }
    const averaged = await vpp();
    assert.ok(averaged < normal - 0.25, `AVERages: ${averaged}, NORMal: ${normal}`);

    // high resolution needs fewer samples than the ADC makes: 1000 points for
    // 5 ms, 250 samples of the ADC in each
    await bb3.write("ACQ:MDEP 1000");
    await bb3.write("ACQ:TYPE NORM");
    const decimated = await vpp();
    await bb3.write("ACQ:TYPE HRES");
    const highRes = await vpp();
    assert.ok(highRes < decimated - 0.25, `HRESolution: ${highRes}, NORMal: ${decimated}`);

    // a pulse of 10 us each 1 ms on CH2, the trigger on it, a sample each
    // 100 us: NORMal sees the pulses only in some captures, PEAK in each
    await bb3.write("SIMU:INP1:NOIS 0");
    await bb3.write("SIMU:INP2:FUNC PULS");
    await bb3.write("SIMU:INP2:DUTY 1");
    await bb3.write("TRIG:EDG:SOUR CH2");
    await bb3.write("TRIG:EDG:LEV 1");
    await bb3.write("TIM:SCAL 0.01");
    await bb3.write("ACQ:TYPE NORM");
    let missed = 0;
    for (let i = 0; i < 10; i++) {
        await freshTrace(bb3, 1);
        if ((await measure(bb3, "VMAX", 2)) < 1) {
            missed++;
        }
    }
    assert.ok(missed > 0, "NORMal misses the pulses in some captures");
    await bb3.write("ACQ:TYPE PEAK");
    for (let i = 0; i < 5; i++) {
        await freshTrace(bb3, 1);
        assertNear(await measure(bb3, "VMAX", 2), 2, { abs: 0.1 });
    }
});

test("demo scope bandwidth: a sine at the bandwidth is 3 dB down, the limit cuts it", options, async bb3 => {
    await waitReady(bb3);
    // 10 MHz is the bandwidth (a fifth of 50 MSa/s): 70.7 % of 3 Vpp
    await bb3.write("SIMU:INP1:FREQ 10E6");
    await bb3.write("TIM:SCAL 50E-9");
    await freshTrace(bb3);
    await freshTrace(bb3);
    const full = await measure(bb3, "VPP");
    assertNear(full, 3 * Math.SQRT1_2, { abs: 0.25 });
    assertNear(await measure(bb3, "FREQ"), 10e6, { rel: 0.02 });
    // the limit: 2 MHz
    await bb3.write("CHAN1:BWL ON");
    await freshTrace(bb3);
    await freshTrace(bb3);
    assert.ok((await measure(bb3, "VPP")) < 0.8, "the bandwidth limit cuts 10 MHz");
    // a slow signal goes through
    await bb3.write("SIMU:INP1:FREQ 1000");
    await bb3.write("TIM:SCAL 500E-6");
    await freshTrace(bb3);
    assertNear(await measure(bb3, "VPP"), 3, { abs: 0.1 });

    // AC coupling removes the DC part
    await bb3.write("CHAN2:COUP AC");
    await freshTrace(bb3);
    await freshTrace(bb3);
    assertNear(await measure(bb3, "VAVG", 2), 0, { abs: 0.05 });
    assertNear(await measure(bb3, "VPP", 2), 2, { abs: 0.1 });
    // GND: 0 V
    await bb3.write("CHAN2:COUP GND");
    await freshTrace(bb3);
    assertNear(await measure(bb3, "VMAX", 2), 0, { abs: 0.03 });
});

test("demo scope autoscale finds the signals", options, async bb3 => {
    await waitReady(bb3);
    await bb3.write("CHAN1:SCAL 10");
    await bb3.write("CHAN1:OFFS 20");
    await bb3.write("CHAN2:SCAL 0.05");
    await bb3.write("TIM:SCAL 0.02");
    await bb3.write("TRIG:EDG:SOUR CH2");
    await bb3.write("AUT");
    for (let i = 0; i < 150 && (await bb3.query("AUT?")) == "1"; i++) {
        await sleep(100);
    }
    assert.equal(await bb3.query("AUT?"), "0");
    // 3 Vpp in 7 divisions: 0.5 V/div; 2 Vpp: 0.5 V/div, the middle (1 V)
    // in the middle of the screen
    assertNear(await bb3.queryFloat("CHAN1:SCAL?"), 0.5);
    assertNear(await bb3.queryFloat("CHAN1:OFFS?"), 0, { abs: 0.05 });
    assertNear(await bb3.queryFloat("CHAN2:SCAL?"), 0.5);
    assertNear(await bb3.queryFloat("CHAN2:OFFS?"), -1, { abs: 0.05 });
    // about three periods on the screen
    assertNear(await bb3.queryFloat("TIM:SCAL?"), 200e-6);
    assert.equal(await bb3.query("TRIG:EDG:SOUR?"), "CH1");
    assertNear(await bb3.queryFloat("TRIG:EDG:LEV?"), 0, { abs: 0.05 });
    // and it triggers
    await freshTrace(bb3);
    assert.equal(await bb3.query("ACQ:STAT?"), "TRIG");
});

test("demo scope rolls from 100 ms/div", options, async bb3 => {
    await waitReady(bb3);
    // 1 kHz at 500 ms/div is much faster than the record shows it: no times,
    // the volts still
    await bb3.write("TIM:SCAL 0.5");
    await sleep(1500);
    assert.equal(await bb3.query("ACQ:STAT?"), "ROLL");
    assert.equal(await measure(bb3, "FREQ"), 9.9e37);
    assert.equal(await measure(bb3, "PWID"), 9.9e37);
    assertNear(await measure(bb3, "VPP"), 3, { abs: 0.2 });

    await bb3.write("SIMU:INP1:FREQ 1");
    await bb3.write("TIM:SCAL 0.1");
    await sleep(300);
    assert.equal(await bb3.query("ACQ:STAT?"), "ROLL");
    // the trace grows from the right: 5 s on the screen at 500 ms/div
    await bb3.write("TIM:SCAL 0.5");
    await sleep(1500);
    const t = await trace(bb3, 0);
    const empty = p => p[0] == 32767 && p[1] == -32768;
    assert.ok(empty(t.points[0]), "the left of the screen is still empty");
    assert.ok(!empty(t.points[600]), "the newest samples on the right");
    // STOP keeps the trace
    await bb3.write("STOP");
    assert.equal(await bb3.query("ACQ:STAT?"), "STOP");
    // the normal sweep doesn't roll
    await bb3.write("TRIG:SWE NORM");
    await bb3.write("RUN");
    await sleep(300);
    assert.notEqual(await bb3.query("ACQ:STAT?"), "ROLL");
});

test("demo scope EXTernal trigger: INITiate and *TRG of BB3+", options, async bb3 => {
    await waitReady(bb3);
    await bb3.write("TRIG:EDG:SOUR EXT");
    await bb3.write("TRIG:SWE NORM");
    await sleep(300);
    const before = (await trace(bb3, 0)).capture;
    await sleep(300);
    assert.equal((await trace(bb3, 0)).capture, before, "no capture without the trigger");
    await bb3.write("TRIG:SOUR BUS");
    await bb3.write("INIT");
    await sleep(200);
    await bb3.write("*TRG");
    await sleep(500);
    assert.equal((await trace(bb3, 0)).capture, before + 1, "one capture for *TRG");
    await sleep(300);
    assert.equal((await trace(bb3, 0)).capture, before + 1);
});

// The library of the scope built for 4 channels, 100 MSa/s, 8 bits and 64 MB
// (tests/build.mjs)
function scopeVariantLibrary() {
    const build = path.join(REPO_ROOT, "modules", "module-demo-scope", "simulator", "build");
    const file = {
        win32: path.join(build, "win64-4ch", "Debug", "module-demo-scope.dll"),
        darwin: path.join(build, "macos-4ch", "module-demo-scope.dylib")
    }[process.platform] ?? path.join(build, "linux-4ch", "module-demo-scope.so");
    if (!fs.existsSync(file)) {
        throw new Error(`${file} not found, build it with node tests/build.mjs`);
    }
    return file;
}

const variantOptions = {
    ...options,
    changeSimulator: dir => fs.copyFileSync(scopeVariantLibrary(), path.join(dir, path.basename(scopeVariantLibrary())))
};

test("demo scope built for 4 channels, 100 MSa/s, 8 bits, 64 MB", variantOptions, async bb3 => {
    await waitReady(bb3);
    assertNear(await bb3.queryFloat("ACQ:SRAT?"), 100e6);
    // 5 ms at 100 MSa/s and 8 samples on each side
    assert.equal(await bb3.queryInt("ACQ:POIN?"), 500016);
    for (const channel of [1, 2, 3, 4]) {
        assert.equal(await bb3.query(`CHAN${channel}:DISP?`), "1");
    }
    await bb3.expectError("CHAN5:DISP ON", -114);

    // IN3 a triangle of 500 Hz, 4 Vpp, IN4 the probe compensation output: 1 kHz
    // from 0 to 3 V
    await freshTrace(bb3, 3);
    assertNear(await measure(bb3, "FREQ", 3), 500, { rel: 0.002 });
    assertNear(await measure(bb3, "VPP", 3), 4, { abs: 0.15 });
    assertNear(await measure(bb3, "FREQ", 4), 1000, { rel: 0.002 });
    assertNear(await measure(bb3, "VTOP", 4), 3, { abs: 0.1 });
    assertNear(await measure(bb3, "VBAS", 4), 0, { abs: 0.1 });
    assert.equal((await trace(bb3, 3)).points.length, 601);

    // the trigger on channel 4: its rising edge in the middle of the screen
    await bb3.write("TRIG:EDG:SOUR CH4");
    await bb3.write("TRIG:EDG:LEV 1.5");
    assert.equal(await bb3.query("TRIG:EDG:SOUR?"), "CH4");
    const t = await freshTrace(bb3, 3);
    // 1.5 V is 1.5 divisions at 1 V/div
    assert.ok(middle(t.points[290]) < 1500 && middle(t.points[310]) > 1500, "rising at the trigger point");

    // MAX: 64 MB of 8-bit samples (1 byte) is 64 M samples, a quarter for each
    // of the four channels, a half for each of two
    await bb3.write("ACQ:MDEP MAX");
    assert.equal(await bb3.queryInt("ACQ:POIN?"), 16777216);
    await bb3.write("CHAN3:DISP OFF");
    await bb3.write("CHAN4:DISP OFF");
    assert.equal(await bb3.queryInt("ACQ:POIN?"), 33554432);

    // the samples of the record are codes of the 8-bit ADC: the top 8 bits of
    // 16 (a multiple of 2^7 in the 15 bits of a sample), 80 us around the
    // zero crossing of the 1.5 V sine at 1 V/div: 0.75 V, about 19 codes
    await bb3.write("ACQ:MDEP AUTO");
    await bb3.write("TRIG:EDG:SOUR CH1");
    await bb3.write("TRIG:EDG:LEV 0");
    await freshTrace(bb3);
    await bb3.write("STOP");
    await sleep(500);
    await bb3.write("WAV:SOUR CH1");
    await bb3.write("WAV:MODE RAW");
    await bb3.write("WAV:FORM WORD");
    await bb3.write("WAV:STAR 1");
    let preamble = (await bb3.query("WAV:PRE?")).split(",").map(Number);
    assertNear(preamble[4], 10e-9);
    const trigger = Math.round(-preamble[5] / preamble[4]);
    await bb3.write(`WAV:STAR ${trigger + 1 - 4000}`);
    await bb3.write(`WAV:STOP ${trigger + 4000}`);
    const data = await bb3.queryBlock("WAV:DATA?");
    assert.equal(data.length, 8000 * 2);
    const codes = new Set();
    for (let i = 0; i < data.length / 2; i++) {
        const sample = data.readInt16LE(2 * i);
        assert.equal(sample & 127, 0, `sample ${i}: ${sample}`);
        codes.add(sample);
    }
    const sorted = [...codes].sort((a, b) => a - b);
    assert.ok(sorted.length >= 15, `${sorted.length} codes`);
    assert.equal(Math.min(...sorted.slice(1).map((code, i) => code - sorted[i])), 128);
});
