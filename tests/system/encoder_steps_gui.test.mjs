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

// The encoder steps of the DCP405+ set fields, chosen in the popup of the user
// switch (action Encoder Step): Auto, the steps of the field, Custom (the
// keypad, a step of any size). The fields have no step values of their own,
// BB3+ makes them from the precision and the range of the field:
// - U SET 5 mV, 50 mV, 0.5 V, 1 V, 5 V
// - I SET in the 5 A range 0.5 mA, 5 mA, 50 mA, 100 mA, 0.5 A, in the 50 mA
//   range 5 uA, 50 uA, 0.5 mA, 1 mA, 5 mA
// When the steps change (the current range, or the precision when the current
// crosses 50 mA in the BEST range) the step never gets bigger: before, the
// step kept its place in the list, so 5 mA became 0.5 A. Each field keeps its
// chosen step when the focus moves to another field and back, also after
// another page.
//
// With a step of the list the encoder rounds the value to the step, so the
// values here are multiples of the step. A custom step is added as it is.
//
// The step of a module field (chosen from its steps or custom) is kept in
// /config.txt ([encoder_stepN]: moduleType, field, step, custom) for the field
// of all the modules of the type.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { DISPLAY_X, DISPLAY_Y, INTERNAL_PAGE, MENU_SETTINGS, PAGE, USER_SWITCH_1, USER_SWITCH_4, activePage, enterOnKeypad, openMainMenu, toastMessage, touch, touchWindow, waitForGui, waitForNoToast, waitForPage, waitForToast } from "../lib/gui.mjs";

// the user switch action Encoder Step, and more of /config.txt
function configWith(text = "") {
    return stateDir => {
        fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[user_switch]\n\taction=1\n" + text);
    };
}

const options = {
    slots: { 1: "dcp405plus" },
    simOnly: true,
    beforeStart: configWith()
};

// the module type of the DCP405+ (MODULE_TYPES of lib/simulator.mjs) and the
// path name of the U SET field in the module metadata
const DCP405PLUS_TYPE = 0x999a;
const U_SET_FIELD = "u.set";

const SELECT_PAGE = INTERNAL_PAGE.SELECT_FROM_ENUM;

// display coordinates of the slot 1 view: U SET has the focus at the start
const U_SET = [132, 385];
const I_SET = [132, 445];
// U SET of the slot 2 view
const U_SET_SLOT2 = [399, 385];

// The items of the popup: Auto, the five steps, Custom. The popup is in the
// middle of the display, its items 56 px apart.
const NUM_ITEMS = 7;
const AUTO = 0;
const CUSTOM = 6;
const stepItem = i => [400, 240 - 28 * NUM_ITEMS + 29 + 56 * i];

// the item of the step popup (1 - 5: the steps)
async function selectStep(bb3, item) {
    await touchWindow(bb3, USER_SWITCH_4);
    assert.equal(await activePage(bb3), SELECT_PAGE);
    await touch(bb3, stepItem(item));
}

// a custom step, typed on the keypad in the unit it shows: the unit of the
// current step
async function customStep(bb3, text) {
    await selectStep(bb3, CUSTOM);
    await waitForPage(bb3, page => page === PAGE.NUMERIC_KEYPAD, "the keypad of the custom step");
    await enterOnKeypad(bb3, text);
    await waitForPage(bb3, page => page === PAGE.MAIN, "the main page");
}

async function turn(bb3, detents) {
    for (let i = 0; i < Math.abs(detents); i++) {
        await bb3.write(`SIMU:ENC ${Math.sign(detents)}`);
        await sleep(400);
    }
    await sleep(300);
}

// the [encoder_stepN] groups of /config.txt, once BB3+ has saved them
async function configSteps(bb3, expectedCount, timeoutMs = 5000) {
    const file = path.join(bb3.sim.stateDir, "storage", "config.txt");
    let steps;
    for (const end = Date.now() + timeoutMs; ;) {
        steps = [];
        let step = null;
        for (const line of fs.readFileSync(file, "utf8").split(/\r?\n/)) {
            const header = /^\[(.*)\]$/.exec(line.trim());
            if (header) {
                step = /^encoder_step\d+$/.test(header[1]) ? {} : null;
                if (step) {
                    steps.push(step);
                }
                continue;
            }
            const property = /^\s*(\w+)=(.*)$/.exec(line);
            if (step && property) {
                step[property[1]] = property[2].replace(/^"|"$/g, "");
            }
        }
        if (steps.length === expectedCount || Date.now() > end) {
            return steps;
        }
        await sleep(100);
    }
}

async function start(bb3) {
    await waitForGui(bb3);
    await bb3.write("INST:SEL CH1");
}

test("encoder steps: the user switch opens the popup, a second time closes it", options, async bb3 => {
    await start(bb3);
    await touchWindow(bb3, USER_SWITCH_4);
    assert.equal(await activePage(bb3), SELECT_PAGE);
    await touchWindow(bb3, USER_SWITCH_4);
    await waitForPage(bb3, page => page === PAGE.MAIN, "the main page");

    // no value has the encoder focus on the main menu: no popup
    await openMainMenu(bb3);
    await touchWindow(bb3, USER_SWITCH_4);
    assert.notEqual(await activePage(bb3), SELECT_PAGE);

    assert.deepEqual(await bb3.errors(), []);
});

test("encoder steps: a toast shows the step when the focus moves to a value", options, async bb3 => {
    await start(bb3);
    const touchCommand = ([x, y]) => `SIMU:TOUCH ${x + DISPLAY_X},${y + DISPLAY_Y}`;
    const PRESS = "SIMU:ENC 0,ON";

    // a touch moves the focus to I SET, the toast is above the main page
    await bb3.write(touchCommand(I_SET));
    assert.match(await waitForToast(bb3, "the step of I SET"), /^Encoder step/);
    assert.equal(await activePage(bb3), PAGE.MAIN);
    await waitForNoToast(bb3);

    // a press moves it to the list of the slots: no toast, the next one to U SET
    await bb3.write(PRESS);
    await sleep(400);
    assert.equal(await toastMessage(bb3), "");
    await bb3.write(PRESS);
    assert.match(await waitForToast(bb3, "the step of U SET"), /^Encoder step/);
    await waitForNoToast(bb3);

    // a touch on the focused field opens the keypad, not the toast
    await bb3.write(touchCommand(U_SET));
    await waitForPage(bb3, page => page === PAGE.NUMERIC_KEYPAD, "the keypad of U SET");
    assert.equal(await toastMessage(bb3), "");

    assert.deepEqual(await bb3.errors(), []);
});

test("encoder steps: U SET has a 1 V step between 0.5 V and 5 V", options, async bb3 => {
    await start(bb3);
    await bb3.write("VOLT 10");
    await sleep(500);

    await selectStep(bb3, 4); // 1 V
    await turn(bb3, 5);
    assertNear(await bb3.queryFloat("VOLT?"), 15, { abs: 1e-4 });

    await selectStep(bb3, 5); // 5 V
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("VOLT?"), 20, { abs: 1e-4 });

    // Auto: the precision with slow turns
    await selectStep(bb3, AUTO);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("VOLT?"), 20.005, { abs: 1e-4 });

    assert.deepEqual(await bb3.errors(), []);
});

test("encoder steps: a custom step is added as it is", options, async bb3 => {
    await start(bb3);
    await bb3.write("VOLT 10");
    await sleep(500);

    await customStep(bb3, "300"); // 0.3 V (the keypad starts with 5 mV)
    await turn(bb3, 2);
    assertNear(await bb3.queryFloat("VOLT?"), 10.6, { abs: 1e-4 });

    // not on its multiples
    await bb3.write("VOLT 10.25");
    await sleep(500);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("VOLT?"), 10.55, { abs: 1e-4 });
    await turn(bb3, -2);
    assertNear(await bb3.queryFloat("VOLT?"), 9.95, { abs: 1e-4 });

    // a step of the list replaces it
    await selectStep(bb3, 3); // 0.5 V
    await bb3.write("VOLT 10.2");
    await sleep(500);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("VOLT?"), 10.5, { abs: 1e-4 });

    // a custom step equal to a step of the list is that step: on its multiples
    await customStep(bb3, "1000"); // 1 V (the keypad starts with 500 mV)
    await bb3.write("VOLT 10.2");
    await sleep(500);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("VOLT?"), 11, { abs: 1e-4 });

    assert.deepEqual(await bb3.errors(), []);
});

test("encoder steps: a custom step is a multiple of the precision of the current range", options, async bb3 => {
    await start(bb3);
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("CURR 0.01");
    await sleep(500);
    await touch(bb3, I_SET);

    // 50 mA range, precision 5 uA
    await customStep(bb3, "300"); // 0.3 mA (the keypad starts with 5 uA)
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 0.0103, { abs: 1e-7 });

    // 5 A range, precision 0.5 mA: 0.5 mA
    await bb3.write("SENS:CURR:RANG 5");
    await bb3.write("CURR 1");
    await sleep(500);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 1.0005, { abs: 1e-6 });

    // and 0.3 mA again in the 50 mA range
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("CURR 0.01");
    await sleep(500);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 0.0103, { abs: 1e-7 });

    assert.deepEqual(await bb3.errors(), []);
});

test("encoder steps: each field keeps its step when the focus moves away and back", options, async bb3 => {
    await start(bb3);
    await bb3.write("VOLT 10");
    await bb3.write("CURR 1");
    await sleep(500);

    await selectStep(bb3, 4); // U SET 1 V

    // I SET has its own step: auto mode (slow turns: the precision 0.5 mA)
    await touch(bb3, I_SET);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 1.0005, { abs: 1e-6 });

    // 0.5 mA, 5 mA, 50 mA, 100 mA, 0.5 A
    await bb3.write("CURR 1");
    await selectStep(bb3, 4); // 100 mA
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

    await customStep(bb3, "300"); // U SET 0.3 V (the keypad starts with 5 mV)
    await touch(bb3, I_SET);
    await selectStep(bb3, 4); // I SET 100 mA

    // the main menu, System Settings, back to the slot views (I SET still has
    // the focus): user switch 1 goes back to the main menu, then to the main
    // page
    await touchWindow(bb3, USER_SWITCH_1);
    await touch(bb3, MENU_SETTINGS);
    await touchWindow(bb3, USER_SWITCH_1);
    await touchWindow(bb3, USER_SWITCH_1);

    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 1.1, { abs: 1e-6 });

    await touch(bb3, U_SET);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("VOLT?"), 10.3, { abs: 1e-4 });

    assert.deepEqual(await bb3.errors(), []);
});

test("encoder steps: in the BEST range 5 mA stays 5 mA above 50 mA", options, async bb3 => {
    await start(bb3);
    await bb3.write("CURR 0.04");
    await sleep(500);
    await touch(bb3, I_SET);

    // below 50 mA: 5 uA, 50 uA, 0.5 mA, 5 mA, 50 mA
    await selectStep(bb3, 4); // 5 mA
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
    await selectStep(bb3, 4); // 1 mA
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 0.011, { abs: 1e-6 });

    await bb3.write("CURR 0.01");
    await selectStep(bb3, 5); // 5 mA
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 0.015, { abs: 1e-6 });

    // 5 A range: 5 mA is still the step (it was 0.5 A, the fifth step)
    await bb3.write("SENS:CURR:RANG 5");
    await sleep(500);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 0.02, { abs: 1e-6 });

    // the 100 mA step
    await bb3.write("CURR 1");
    await selectStep(bb3, 4); // 100 mA
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("CURR?"), 1.1, { abs: 1e-6 });

    await bb3.write("CURR 1");
    await selectStep(bb3, 5); // 0.5 A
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

test("encoder steps: the step of a module field is saved in /config.txt", options, async bb3 => {
    await start(bb3);

    // a step of the list
    await selectStep(bb3, 2); // U SET 50 mV
    assert.deepEqual(await configSteps(bb3, 1), [
        { moduleType: String(DCP405PLUS_TYPE), field: U_SET_FIELD, step: "0.05", custom: "0" }
    ]);

    // a custom step instead
    await customStep(bb3, "300"); // 0.3 V (the keypad starts with 50 mV)
    assert.deepEqual(await configSteps(bb3, 1), [
        { moduleType: String(DCP405PLUS_TYPE), field: U_SET_FIELD, step: "0.3", custom: "1" }
    ]);

    // Auto removes it
    await selectStep(bb3, AUTO);
    assert.deepEqual(await configSteps(bb3, 0), []);

    assert.deepEqual(await bb3.errors(), []);
});

test("encoder steps: the custom step of a module field is read from /config.txt", {
    ...options,
    beforeStart: configWith(`[encoder_step1]\n\tmoduleType=${DCP405PLUS_TYPE}\n\tfield="${U_SET_FIELD}"\n\tstep=0.25\n\tcustom=1\n`)
}, async bb3 => {
    await start(bb3);
    await bb3.write("VOLT 10");
    await sleep(500);
    await turn(bb3, 2);
    assertNear(await bb3.queryFloat("VOLT?"), 10.5, { abs: 1e-4 });

    assert.deepEqual(await bb3.errors(), []);
});

test("encoder steps: the chosen step of a module field is read from /config.txt", {
    ...options,
    beforeStart: configWith(`[encoder_step1]\n\tmoduleType=${DCP405PLUS_TYPE}\n\tfield="${U_SET_FIELD}"\n\tstep=0.05\n\tcustom=0\n`)
}, async bb3 => {
    await start(bb3);
    await bb3.write("VOLT 10.012");
    await sleep(500);
    // a step of the list: on its multiples
    await turn(bb3, 2);
    assertNear(await bb3.queryFloat("VOLT?"), 10.1, { abs: 1e-4 });

    assert.deepEqual(await bb3.errors(), []);
});

test("encoder steps: the custom step of a module field is for all the modules of the type", {
    ...options,
    slots: { 1: "dcp405plus", 2: "dcp405plus" }
}, async bb3 => {
    await start(bb3);
    await bb3.write("INST:SEL CH2");
    await bb3.write("VOLT 10");
    await sleep(500);

    await customStep(bb3, "300"); // slot 1 U SET 0.3 V

    await touch(bb3, U_SET_SLOT2);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("VOLT?"), 10.3, { abs: 1e-4 });

    assert.deepEqual(await bb3.errors(), []);
});
