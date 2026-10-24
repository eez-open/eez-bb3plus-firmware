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

// The function generator page (src/bb3/function-generator) with a tracking
// group of different module types, driven by touches (SIMUlator:TOUCH): a
// change goes to the whole group, a value outside the range of one of them is
// refused before anything is changed.

import assert from "node:assert/strict";

import { assertNear, test } from "../lib/bb3test.mjs";
import { MENU_FUNCTION_GENERATOR, enterOnKeypad, openMainMenu, touch } from "../lib/gui.mjs";

// CH1 the DCP405+ (function generator up to 200 Hz), CH2 the demo PSU (up to
// 1 kHz)
const options = { slots: { 1: "dcp405plus", 3: "demo-psu" }, simOnly: true };

// display coordinates
const RESOURCE_ROWS = [[100, 235], [100, 287]]; // 101 Ch1 U, 301 Ch2 U
const FREQUENCY = [497, 293]; // a touch opens the keypad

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
    await enterOnKeypad(bb3, "500");

    const [ch1, ch2] = await frequencies(bb3);
    assertNear(ch1, 10, { abs: 1e-3 });
    assertNear(ch2, 10, { abs: 1e-3 });
    assert.deepEqual(await bb3.errors(), []);
});
