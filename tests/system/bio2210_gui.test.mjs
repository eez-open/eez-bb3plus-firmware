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

// The pages of the BIO2210 (module-bio2210.eez-project), driven by touches
// (SIMUlator:TOUCH). A flow error resets the module, so its settings are lost then.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { openSlotSettings, touch, waitForGui } from "../lib/gui.mjs";

const options = { slots: { 2: "bio2210" }, simOnly: true };

// display coordinates
const BACK = [34, 452];
// the settings of the slot
const AOUT1 = [334, 80];
const SWITCHES = [399, 315];
const PWM_AND_CLOCK = [399, 379];
// the page PWM and clock, state
const PWM_STATES = [104, 169, 234, 299].map(y => [272, y]);
// the switches page, trigger mode of SW1 and its second item
const SWITCH1_TRIGGER_MODE = [256, 67];
const FUNCTION_GENERATOR_ITEM = [256, 181];

// waits until the answer to the query is the expected one
async function waitFor(bb3, query, expected) {
    let answer;
    for (let i = 0; i < 40; i++) {
        answer = await bb3.query(query);
        if (answer === expected) {
            return;
        }
        await sleep(50);
    }
    assert.equal(answer, expected, query);
}

// Each page keeps the number of its channel for its watches, also after it is closed
test("bio2210 pages: PWM after the page of an analog output", options, async bb3 => {
    await waitForGui(bb3);
    await openSlotSettings(bb3, 2);
    await touch(bb3, AOUT1);
    await touch(bb3, BACK);
    await touch(bb3, PWM_AND_CLOCK);
    const states = [0, 0, 0, 0];
    for (let i = 0; i < 4; i++) {
        await touch(bb3, PWM_STATES[i]);
        states[i] = 1;
        await waitFor(bb3, "SOUR:PWM:STAT? (@213:216)", states.join(","));
    }
    assert.deepEqual(await bb3.errors(), []);
});

test("bio2210 pages: PWM with the digital outputs in the function generator", options, async bb3 => {
    await waitForGui(bb3);
    await bb3.write("INST:SEL (@202)");
    for (let pin = 1; pin <= 7; pin++) {
        await bb3.write(`SOUR:DIG:MODE ${pin},FUNC`);
    }
    await openSlotSettings(bb3, 2);
    await touch(bb3, AOUT1);
    await touch(bb3, BACK);
    await touch(bb3, PWM_AND_CLOCK);
    // the page shows what has the pin, there is nothing to touch
    for (const state of PWM_STATES) {
        await touch(bb3, state);
    }
    assert.equal(await bb3.query("SOUR:PWM:STAT? (@213:216)"), "0,0,0,0");
    // the module was not reset
    assert.equal(await bb3.queryStr("SOUR:DIG:MODE? 7"), "FUNC");
    assert.deepEqual(await bb3.errors(), []);
});

test("bio2210 pages: a switch in the function generator", options, async bb3 => {
    await waitForGui(bb3);
    await bb3.write("INST:SEL (@217)");
    await openSlotSettings(bb3, 2);
    await touch(bb3, SWITCHES);
    await touch(bb3, SWITCH1_TRIGGER_MODE);
    await touch(bb3, FUNCTION_GENERATOR_ITEM);
    await waitFor(bb3, "SOUR:DIG:MODE? 1", "FUNC");
    assert.deepEqual(await bb3.errors(), []);
});
