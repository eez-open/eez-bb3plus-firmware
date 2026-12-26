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

// The over-voltage protection of the digital inputs of the BIO2210 (module-bio2210
// din.c). The settings BIO2210_CLAMP and BIO2210_CLAMP_SWITCH of its simulator put an
// over-voltage on an input while a low-side switch is on.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { openSlotSettings, touch, waitForGui, waitForNoToast, waitForToast } from "../lib/gui.mjs";

const options = { slots: { 2: "bio2210" }, simOnly: true, env: { BIO2210_CLAMP: "3", BIO2210_CLAMP_SWITCH: "1" } };

const TRIPPED = 201;

// display coordinates
const DIGITAL_INPUTS = [399, 180];
const CLEAR_PROTECTION = [400, 145];
const DIN1_STATE = [62, 401];
const CONFIRM = [400, 145];

const setVoltage = async (bb3, on) => await bb3.write(`ROUT:${on ? "CLOS" : "OPEN"} (@217)`);

async function waitForTripped(bb3, tripped) {
    for (let i = 0; (await bb3.query("INP:PROT:TRIP? (@201)")) !== (tripped ? "1" : "0"); i++) {
        assert.ok(i < 40, `the protection is ${tripped ? "not " : ""}tripped`);
        await sleep(50);
    }
}

test("bio2210 over-voltage: the digital inputs are blocked until the protection is cleared", options, async bb3 => {
    await bb3.write("INST:SEL (@202)");
    await bb3.write("SOUR:DIG:DATA 1");
    await bb3.write("INST:SEL (@201)");
    await bb3.write("INP:DIG 2,OFF");
    await bb3.write("COMM:UART:STAT ON");
    assert.equal(await bb3.query("INP:PROT:TRIP?"), "0");
    // nothing to clear
    await bb3.write("INP:PROT:CLE");
    assert.equal(await bb3.queryInt("MEAS:DIG?"), 1);

    await setVoltage(bb3, true);
    await waitForTripped(bb3, true);
    await bb3.expectError("MEAS:DIG?", TRIPPED);
    await bb3.expectError("INP:DIG 2,ON", TRIPPED);
    await bb3.expectError("COMM:UART:REC:TEXT?", TRIPPED);
    await bb3.expectError("COMM:UART:REC:COUN?", TRIPPED);
    assert.equal(await bb3.query("DIAG:MOD:STAT?"), "1,0");
    // the voltage is still there
    await bb3.expectError("INP:PROT:CLE", -221);
    // *RST turns the switch off, the voltage was there a moment before
    await bb3.write("*RST");
    assert.equal(await bb3.query("INP:PROT:TRIP? (@201)"), "1");
    // *RST without the voltage
    await sleep(1500);
    await bb3.write("*RST");
    await waitForTripped(bb3, false);
});

test("bio2210 over-voltage: cleared after the voltage is removed", options, async bb3 => {
    await bb3.write("INST:SEL (@201)");
    await bb3.write("INP:DIG 2,OFF");
    await setVoltage(bb3, true);
    await waitForTripped(bb3, true);
    await setVoltage(bb3, false);
    // blocked also without the voltage
    await sleep(1500);
    await bb3.expectError("MEAS:DIG?", TRIPPED);

    await bb3.write("INP:PROT:CLE");
    assert.equal(await bb3.query("INP:PROT:TRIP?"), "0");
    assert.equal(await bb3.queryInt("MEAS:DIG?"), 0);
    assert.equal(await bb3.query("INP:DIG? 1"), "1");
    assert.equal(await bb3.query("INP:DIG? 2"), "0");

    // it trips again
    await setVoltage(bb3, true);
    await waitForTripped(bb3, true);

    await bb3.expectError("INP:PROT:CLE (@202)", -241);
    await bb3.expectError("INP:PROT:TRIP? (@203)", -241);
});

test("bio2210 over-voltage: the message and the page of the digital inputs", options, async bb3 => {
    await waitForGui(bb3);
    await setVoltage(bb3, true);
    assert.equal(await waitForToast(bb3, "the over-voltage"), "Slot 2 DIN over-voltage (DIN3), blocked");
    // it slides in, the touches meanwhile are lost
    await sleep(500);
    await touch(bb3, CONFIRM);
    await waitForNoToast(bb3);

    await openSlotSettings(bb3, 2);
    await touch(bb3, DIGITAL_INPUTS);
    // nothing happens while the voltage is there
    await touch(bb3, CLEAR_PROTECTION);
    assert.equal(await bb3.query("INP:PROT:TRIP? (@201)"), "1");
    await bb3.write("INST:SEL (@201)");
    await setVoltage(bb3, false);
    await sleep(1500);
    await touch(bb3, CLEAR_PROTECTION);
    await waitForTripped(bb3, false);
    assert.equal(await bb3.query("INP:DIG? 1"), "1");
    // the group with the button is gone, the page works again
    await touch(bb3, DIN1_STATE);
    assert.deepEqual(await bb3.errors(), []);
});
