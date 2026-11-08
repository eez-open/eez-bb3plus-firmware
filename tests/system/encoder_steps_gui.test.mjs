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

// The encoder steps of the DCP405+ set fields, chosen with the user switch
// (action Encoder Step). The fields have no step values of their own, BB3+
// makes them from the precision and the range of the field:
// - U SET 5 mV, 50 mV, 0.5 V, 1 V, 5 V
// - I SET in the 5 A range 0.5 mA, 5 mA, 50 mA, 100 mA, 0.5 A, in the 50 mA
//   range 5 uA, 50 uA, 0.5 mA, 1 mA, 5 mA
// When the steps change (the current range, or the precision when the current
// crosses 50 mA in the BEST range) the step never gets bigger: before, the
// step kept its place in the list, so 5 mA became 0.5 A. Each field keeps its
// chosen step when the focus moves to another field and back, also after
// another page.
//
// In a step mode the encoder rounds the value to the step, so the values here
// are multiples of the step.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { MENU_SETTINGS, USER_SWITCH_1, USER_SWITCH_4, touch, touchWindow } from "../lib/gui.mjs";

const options = {
    slots: { 1: "dcp405plus" },
    simOnly: true,
    // the user switch action Encoder Step
    beforeStart: stateDir => {
        fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[user_switch]\n\taction=1\n");
    }
};

// display coordinates of the slot 1 view: U SET has the focus at the start
const U_SET = [132, 385];
const I_SET = [132, 445];

// the next step (after the last one: auto mode)
async function nextStep(bb3, times = 1) {
    for (let i = 0; i < times; i++) {
        await touchWindow(bb3, USER_SWITCH_4);
    }
}

async function turn(bb3, detents) {
    for (let i = 0; i < Math.abs(detents); i++) {
        await bb3.write(`SIMU:ENC ${Math.sign(detents)}`);
        await sleep(400);
    }
    await sleep(300);
}

async function start(bb3) {
    // the first touch after the start can be lost while the GUI starts
    await sleep(3000);
    await bb3.write("INST:SEL CH1");
}

test("encoder steps: U SET has a 1 V step between 0.5 V and 5 V", options, async bb3 => {
    await start(bb3);
    await bb3.write("VOLT 10");
    await sleep(500);

    await nextStep(bb3, 4); // 1 V
    await turn(bb3, 5);
    assertNear(await bb3.queryFloat("VOLT?"), 15, { abs: 1e-4 });

    await nextStep(bb3); // 5 V
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("VOLT?"), 20, { abs: 1e-4 });

    assert.deepEqual(await bb3.errors(), []);
});

test("encoder steps: each field keeps its step when the focus moves away and back", options, async bb3 => {
    await start(bb3);
    await bb3.write("VOLT 10");
    await bb3.write("CURR 1");
    await sleep(500);

    await nextStep(bb3, 4); // U SET 1 V

    // I SET has its own step: auto mode (slow turns: the precision 0.5 mA)
    await touch(bb3, I_SET);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 1.0005, { abs: 1e-6 });

    // 0.5 mA, 5 mA, 50 mA, 100 mA, 0.5 A
    await bb3.write("CURR 1");
    await nextStep(bb3, 4); // 100 mA
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 1.1, { abs: 1e-6 });

    // back on U SET: 1 V
    await touch(bb3, U_SET);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("VOLT?"), 11, { abs: 1e-4 });

    // back on I SET: 100 mA
    await touch(bb3, I_SET);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 1.2, { abs: 1e-6 });

    assert.deepEqual(await bb3.errors(), []);
});

test("encoder steps: the fields keep their steps after another page", options, async bb3 => {
    await start(bb3);
    await bb3.write("VOLT 10");
    await bb3.write("CURR 1");
    await sleep(500);

    await nextStep(bb3, 4); // U SET 1 V
    await touch(bb3, I_SET);
    await nextStep(bb3, 4); // I SET 100 mA

    // the main menu, System Settings, back to the slot views (I SET still has
    // the focus); the menu button only closes the toast of the step while it
    // is shown
    await sleep(4000);
    await touchWindow(bb3, USER_SWITCH_1);
    await touch(bb3, MENU_SETTINGS);
    await touchWindow(bb3, USER_SWITCH_1);

    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 1.1, { abs: 1e-6 });

    await touch(bb3, U_SET);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("VOLT?"), 11, { abs: 1e-4 });

    assert.deepEqual(await bb3.errors(), []);
});

test("encoder steps: in the BEST range 5 mA stays 5 mA above 50 mA", options, async bb3 => {
    await start(bb3);
    await bb3.write("CURR 0.04");
    await sleep(500);
    await touch(bb3, I_SET);

    // below 50 mA: 5 uA, 50 uA, 0.5 mA, 5 mA, 50 mA
    await nextStep(bb3, 4); // 5 mA
    await turn(bb3, 2);
    assertNear(await bb3.queryFloat("CURR?"), 0.05, { abs: 1e-6 });

    // above 50 mA: 0.5 mA, 5 mA, 50 mA, 100 mA, 0.5 A
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 0.055, { abs: 1e-6 });

    assert.deepEqual(await bb3.errors(), []);
});

test("encoder steps: the current range never makes the step bigger", options, async bb3 => {
    await start(bb3);
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("CURR 0.01");
    await sleep(500);
    await touch(bb3, I_SET);

    // 50 mA range: 5 uA, 50 uA, 0.5 mA, 1 mA, 5 mA
    await nextStep(bb3, 4); // 1 mA
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 0.011, { abs: 1e-6 });

    await bb3.write("CURR 0.01");
    await nextStep(bb3); // 5 mA
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 0.015, { abs: 1e-6 });

    // 5 A range: 5 mA is still the step (it was 0.5 A, the fifth step)
    await bb3.write("SENS:CURR:RANG 5");
    await sleep(500);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 0.02, { abs: 1e-6 });

    // the 100 mA step
    await bb3.write("CURR 1");
    await nextStep(bb3, 2); // 50 mA, 100 mA
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 1.1, { abs: 1e-6 });

    await bb3.write("CURR 1");
    await nextStep(bb3); // 0.5 A
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 1.5, { abs: 1e-6 });

    // 50 mA range: the largest step, 5 mA (the current is limited to 50 mA)
    await bb3.write("SENS:CURR:RANG 0.05");
    await sleep(500);
    assertNear(await bb3.queryFloat("CURR?"), 0.05, { abs: 1e-6 });
    await turn(bb3, -1);
    assertNear(await bb3.queryFloat("CURR?"), 0.045, { abs: 1e-6 });

    // and back in the 5 A range still 5 mA, not 0.5 A
    await bb3.write("SENS:CURR:RANG 5");
    await sleep(500);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 0.05, { abs: 1e-6 });

    assert.deepEqual(await bb3.errors(), []);
});
