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

// The alarm of a module fault (bb3/fault_alarm.h), here a tripped protection: a message
// that stays until the user confirms it or the protection is cleared, and a beep every
// second for 15 s meanwhile. SIMUlator:BUZZer? counts the sounds.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { toastMessage, touch, waitForGui, waitForNoToast, waitForToast } from "../lib/gui.mjs";

const simOnly = true;

// display coordinates
const CONFIRM = [400, 145];
const OUTSIDE = [700, 440];

// A message slides in, the touches meanwhile are lost
async function confirm(bb3) {
    await sleep(500);
    await touch(bb3, CONFIRM);
}

const countBeeps = async bb3 => Number((await bb3.query("SIMU:BUZZ?")).split(",")[0]);

// the load takes more than the current set
async function tripOcp(bb3, channel) {
    await bb3.write(`INST:SEL ${channel}`);
    await bb3.write("SIMU:LOAD 10");
    await bb3.write("VOLT 10");
    await bb3.write("CURR 0.1");
    await bb3.write("CURR:PROT:STAT ON");
    await bb3.write("OUTP ON");
    for (let i = 0; (await bb3.query("CURR:PROT:TRIP?")) !== "1"; i++) {
        assert.ok(i < 100, "the OCP doesn't trip");
        await sleep(50);
    }
}

for (const name of ["dcp405plus", "demo-psu"]) {
    const options = { slots: { 1: name }, simOnly };

    test(`fault alarm, ${name}: until it is confirmed`, options, async bb3 => {
        await waitForGui(bb3);
        await bb3.write("SYST:BEEP:STAT ON");
        const before = await countBeeps(bb3);
        await tripOcp(bb3, "CH1");
        assert.equal(await waitForToast(bb3, "the OCP"), "Ch1 OCP tripped");
        await sleep(2500);
        assert.ok(await countBeeps(bb3) - before >= 3, "a beep every second");

        await touch(bb3, OUTSIDE);
        assert.equal(await toastMessage(bb3), "Ch1 OCP tripped");

        await confirm(bb3);
        await waitForNoToast(bb3);
        const confirmed = await countBeeps(bb3);
        await sleep(2500);
        assert.equal(await countBeeps(bb3), confirmed);
        // the protection is not cleared by that
        assert.equal(await bb3.query("CURR:PROT:TRIP?"), "1");
    });
}

test("fault alarm: until the protection is cleared", { slots: { 1: "dcp405plus" }, simOnly }, async bb3 => {
    await waitForGui(bb3);
    await tripOcp(bb3, "CH1");
    await waitForToast(bb3, "the OCP");
    await bb3.write("OUTP:PROT:CLE");
    await waitForNoToast(bb3);

    // and again
    await tripOcp(bb3, "CH1");
    assert.equal(await waitForToast(bb3, "the OCP again"), "Ch1 OCP tripped");
});

test("fault alarm: 15 s of beeps, the message stays", { slots: { 1: "dcp405plus" }, simOnly }, async bb3 => {
    await waitForGui(bb3);
    await bb3.write("SYST:BEEP:STAT ON");
    const before = await countBeeps(bb3);
    await tripOcp(bb3, "CH1");
    await waitForToast(bb3, "the OCP");
    await sleep(14000);
    assert.ok(await countBeeps(bb3) - before >= 13);
    await sleep(3500);
    const after = await countBeeps(bb3);
    assert.equal(after - before, 16);
    await sleep(2500);
    assert.equal(await countBeeps(bb3), after);
    assert.equal(await toastMessage(bb3), "Ch1 OCP tripped");
});

test("fault alarm: of two channels, each is confirmed", { slots: { 1: "dcp405plus", 2: "demo-psu" }, simOnly }, async bb3 => {
    await waitForGui(bb3);
    await tripOcp(bb3, "CH1");
    await tripOcp(bb3, "CH2");
    const first = await waitForToast(bb3, "the first OCP");
    await confirm(bb3);
    const second = await waitForToast(bb3, "the second OCP");
    assert.deepEqual([first, second].sort(), ["Ch1 OCP tripped", "Ch2 OCP tripped"]);
    await confirm(bb3);
    await waitForNoToast(bb3);
});
