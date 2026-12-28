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

// The function generator page (src/bb3/function-generator), driven by touches
// (SIMUlator:TOUCH): a channel with only a voltage resource runs, and with a
// tracking group of different module types a change goes to the whole group,
// a value outside the range of one of them is refused before anything is
// changed. The magnifiers over the preview change its period. A tap anywhere in
// a row of the select channels page checks the channel.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";

import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { MENU_FUNCTION_GENERATOR, PAGE, enterOnKeypad, openMainMenu, touch, waitForPage } from "../lib/gui.mjs";

// CH1 the DCP405+ (function generator up to 200 Hz), CH2 the demo PSU (up to
// 1 kHz)
const options = { slots: { 1: "dcp405plus", 3: "demo-psu" }, simOnly: true };

// display coordinates
const RESOURCE_ROWS = [[100, 235], [100, 287]]; // 101 Ch1 U, 301 Ch2 U
const FREQUENCY = [497, 293]; // the first touch focuses it, the second one opens the keypad
// the magnifiers over the preview, the minus on the left and the plus on the
// right as on the history page
const ZOOM_OUT = [409, 31];
const ZOOM_IN = [479, 31];
const START = [603, 453];
const SELECT_CHANNELS = [435, 453];
// the select channels page
const SELECT_CHANNELS_FIRST_ROW = [100, 30];
const SELECT_CHANNELS_SET = [697, 453];

// The demo PSU lists only the voltage (SYST:CHAN:FUNC?), so the page puts
// only U in the function generator and the current stays fixed.
test("function generator: Start runs a channel with only a voltage resource", { slots: { 1: "demo-psu" }, simOnly: true }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:FUNC:SHAP DC");
    await bb3.write("VOLT:FUNC:AMPL 5");

    await openMainMenu(bb3);
    await touch(bb3, MENU_FUNCTION_GENERATOR);
    await touch(bb3, SELECT_CHANNELS);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_FUNCTION_GENERATOR_SELECT_CHANNELS, "the select channels page");
    await touch(bb3, SELECT_CHANNELS_FIRST_ROW);
    await touch(bb3, SELECT_CHANNELS_SET);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_FUNCTION_GENERATOR, "the function generator page");
    assert.equal(await bb3.queryStr("VOLT:MODE?"), "FUNC");
    assert.equal(await bb3.queryStr("CURR:MODE?"), "FIX");

    await touch(bb3, START);
    let voltage;
    for (let i = 0; i < 20; i++) {
        voltage = await bb3.queryFloat("MEAS:VOLT?");
        if (Math.abs(voltage - 5) < 0.1) {
            break;
        }
        await sleep(100);
    }
    assertNear(voltage, 5, { abs: 0.1 });
    assert.equal(await bb3.queryInt("OUTP?"), 1);
    assert.deepEqual(await bb3.errors(), []);
});

// The texts of a row (the module, the kind, the range and the highest frequency)
// are over its check box: a tap on them checks it too.
test("function generator: a tap anywhere in a row checks the channel", { slots: { 1: "demo-psu" }, simOnly: true }, async bb3 => {
    const isIn = async () => (await bb3.queryStr("VOLT:MODE?")) === "FUNC";
    let inFunctionGenerator = await isIn();

    await openMainMenu(bb3);
    await touch(bb3, MENU_FUNCTION_GENERATOR);
    for (const x of [300, 600, 780]) {
        await touch(bb3, SELECT_CHANNELS);
        await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_FUNCTION_GENERATOR_SELECT_CHANNELS, "the select channels page");
        await touch(bb3, [x, SELECT_CHANNELS_FIRST_ROW[1]]);
        await touch(bb3, SELECT_CHANNELS_SET);
        await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_FUNCTION_GENERATOR, "the function generator page");
        inFunctionGenerator = !inFunctionGenerator;
        assert.equal(await isIn(), inFunctionGenerator, `a tap at ${x}`);
    }
    assert.deepEqual(await bb3.errors(), []);
});

async function frequencies(bb3) {
    const result = [];
    for (const channel of [1, 2]) {
        await bb3.write(`INST:SEL CH${channel}`);
        result.push(await bb3.queryFloat("VOLT:FUNC:FREQ?"));
    }
    return result;
}

// the tracked channels in the function generator with a sine, the page with
// the resource of the demo PSU
async function openWithTrackedSine(bb3) {
    await bb3.write("OUTP:TRAC (@101,301)");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:MODE FUNC");
    await bb3.write("VOLT:FUNC:SHAP SIN");
    await bb3.write("VOLT:FUNC:FREQ 10");
    await openMainMenu(bb3);
    await touch(bb3, MENU_FUNCTION_GENERATOR);
    await touch(bb3, RESOURCE_ROWS[1]);
}

test("function generator, tracking: a frequency goes to the group", options, async bb3 => {
    await openWithTrackedSine(bb3);

    await touch(bb3, FREQUENCY);
    await touch(bb3, FREQUENCY);
    await enterOnKeypad(bb3, "150");

    const [ch1, ch2] = await frequencies(bb3);
    assertNear(ch1, 150, { abs: 1e-3 });
    assertNear(ch2, 150, { abs: 1e-3 });
    assert.deepEqual(await bb3.errors(), []);
});

test("function generator, tracking: a frequency outside one range is refused", options, async bb3 => {
    await openWithTrackedSine(bb3);

    // in the range of the demo PSU, not of the DCP405+
    await touch(bb3, FREQUENCY);
    await touch(bb3, FREQUENCY);
    await enterOnKeypad(bb3, "500");

    const [ch1, ch2] = await frequencies(bb3);
    assertNear(ch1, 10, { abs: 1e-3 });
    assertNear(ch2, 10, { abs: 1e-3 });
    assert.deepEqual(await bb3.errors(), []);
});

// The period of the preview in seconds, from a saved profile: it has no SCPI query.
async function previewPeriod(bb3) {
    const file = path.join(bb3.sim.stateDir, "storage", "Profiles", "1.profile");
    fs.rmSync(file, { force: true });
    await bb3.write("*SAV 1");
    let match;
    for (let i = 0; i < 50 && !match; i++) {
        await sleep(100);
        match = fs.existsSync(file) && /\tpreviewPeriod=(\S+)\n/.exec(fs.readFileSync(file, "utf8"));
    }
    assert.ok(match, "previewPeriod in the profile");
    return parseFloat(match[1]);
}

test("function generator: the plus magnifies the preview, the minus shows a longer period", options, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:MODE FUNC");
    await openMainMenu(bb3);
    await touch(bb3, MENU_FUNCTION_GENERATOR);
    assertNear(await previewPeriod(bb3), 0.2, { abs: 1e-6 });

    await touch(bb3, ZOOM_IN);
    assertNear(await previewPeriod(bb3), 0.1, { abs: 1e-6 });

    await touch(bb3, ZOOM_OUT);
    await touch(bb3, ZOOM_OUT);
    assertNear(await previewPeriod(bb3), 0.5, { abs: 1e-6 });
    assert.deepEqual(await bb3.errors(), []);
});
