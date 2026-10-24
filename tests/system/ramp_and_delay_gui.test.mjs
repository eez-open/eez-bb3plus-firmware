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

// The ramp and delay page (src/bb3/gui/page_sys_settings.cpp) with coupled and
// tracked channels, driven by touches (SIMUlator:TOUCH): the follower of a
// series or parallel coupling has a read-only row and gets the leader's ramp
// and delay, an edit of a tracked channel changes all the tracked channels.

import assert from "node:assert/strict";

import { assertNear, test } from "../lib/bb3test.mjs";
import { MENU_SETTINGS, enterOnKeypad, openMainMenu, touch } from "../lib/gui.mjs";

const options = { slots: { 1: "dcp405plus", 2: "dcp405plus" }, simOnly: true };

// display coordinates
const SETTINGS_RAMP_AND_DELAY = [497, 161];
const ROW_Y = [271, 313]; // CH1, CH2
const ROW_CHECKBOX_X = 35;
const ROW_U_RAMP_DURATION_X = 289;
const ROW_OUTPUT_DELAY_X = 707;
const PAGE_SET = [697, 452];

async function openRampAndDelayPage(bb3) {
    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await touch(bb3, SETTINGS_RAMP_AND_DELAY);
}

// the first touch of a value focuses it, the second opens the keypad
async function enterValue(bb3, point, text) {
    await touch(bb3, point);
    await touch(bb3, point);
    await enterOnKeypad(bb3, text);
}

async function channelQuery(bb3, channel, query) {
    await bb3.write(`INST:SEL CH${channel}`);
    return bb3.query(query);
}

test("ramp page, series: the follower's row can't be changed", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SER");
    await openRampAndDelayPage(bb3);

    // the checkbox of the follower's row (it has none, the row is read-only)
    await touch(bb3, [ROW_CHECKBOX_X, ROW_Y[1]]);
    await touch(bb3, PAGE_SET);

    for (const channel of [1, 2]) {
        assert.equal(await channelQuery(bb3, channel, "VOLT:MODE?"), "FIX", `CH${channel}`);
    }
    assert.deepEqual(await bb3.errors(), []);
});

test("ramp page, series: the leader's ramp and delay go to the follower", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SER");
    await openRampAndDelayPage(bb3);

    await touch(bb3, [ROW_CHECKBOX_X, ROW_Y[0]]);
    await enterValue(bb3, [ROW_U_RAMP_DURATION_X, ROW_Y[0]], "50");
    await enterValue(bb3, [ROW_OUTPUT_DELAY_X, ROW_Y[0]], "0.2");
    await touch(bb3, PAGE_SET);

    for (const channel of [1, 2]) {
        assert.equal(await channelQuery(bb3, channel, "VOLT:MODE?"), "STEP", `CH${channel}`);
        assert.equal(await channelQuery(bb3, channel, "CURR:MODE?"), "STEP", `CH${channel}`);
        assert.equal(await channelQuery(bb3, channel, "OUTP:TRIG?"), "1", `CH${channel}`);
        assertNear(parseFloat(await channelQuery(bb3, channel, "VOLT:RAMP:DUR?")), 0.05, { abs: 1e-6 });
        assertNear(parseFloat(await channelQuery(bb3, channel, "OUTP:DEL:DUR?")), 0.2, { abs: 1e-6 });
    }
    assert.deepEqual(await bb3.errors(), []);
});

test("ramp page, tracking: an edit changes all the tracked channels", options, async bb3 => {
    await bb3.write("OUTP:TRAC (@101,201)");
    await openRampAndDelayPage(bb3);

    await touch(bb3, [ROW_CHECKBOX_X, ROW_Y[1]]);
    await enterValue(bb3, [ROW_U_RAMP_DURATION_X, ROW_Y[0]], "50");
    await enterValue(bb3, [ROW_OUTPUT_DELAY_X, ROW_Y[1]], "0.2");
    await touch(bb3, PAGE_SET);

    for (const channel of [1, 2]) {
        assert.equal(await channelQuery(bb3, channel, "VOLT:MODE?"), "STEP", `CH${channel}`);
        assertNear(parseFloat(await channelQuery(bb3, channel, "VOLT:RAMP:DUR?")), 0.05, { abs: 1e-6 });
        assertNear(parseFloat(await channelQuery(bb3, channel, "OUTP:DEL:DUR?")), 0.2, { abs: 1e-6 });
    }
    assert.deepEqual(await bb3.errors(), []);
});
