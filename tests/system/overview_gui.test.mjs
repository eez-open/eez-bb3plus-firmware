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

// The Overview of the max view of the MIO168+ and the BIO2210: a tap anywhere
// on an analog input selects its range, a tap anywhere on an analog output
// opens the numeric keypad, with the ranges for AOUT1 and AOUT2 of the MIO168+
// (page numeric_keypad_with_ranges). The range is set together with the value.
// The other sections and views: slot_tiles_gui.test.mjs.

import assert from "node:assert/strict";

import { assertNear, test } from "../lib/bb3test.mjs";
import {
    KEYPAD, KEYPAD_CANCEL, KEYPAD_OK, PAGE, enterOnKeypad, inKeypadWithRanges, keypadRange, showAllOnMainPage, touch, waitForGui
} from "../lib/gui.mjs";
import { mainPage, openKeypad, openKeypads, openRanges, picture } from "../lib/slot_tiles.mjs";

const options = module => ({
    slots: { 1: module },
    simOnly: true,
    // the max view of slot 1
    beforeStart: showAllOnMainPage("layout=4")
});

// Display coordinates: eight columns of 78 px with gaps of 8 px. A wide tile
// is two of them (four of the analog outputs of the BIO2210).
const COLUMN = 86;
const column = i => 108 + COLUMN * i + 39;

const OFF = 0;
const V_0_TO_10 = 2;
const V_PLUS_MINUS_5 = 3;
const MA_4_TO_20 = 5;

const KEY_MAX = inKeypadWithRanges([541, 288]);

test("mio168plus overview: a tap anywhere on an analog input selects its range", options("mio168plus"), async bb3 => {
    await waitForGui(bb3);
    await openRanges(bb3, [108, 217, 164, 95]);
    assert.equal(await bb3.query("SENS:VOLT:RANG? (@103)"), "0");
    await touch(bb3, [190, 250]);
    await touch(bb3, [160, 358]);
    await mainPage(bb3, "a range is selected");
    assert.equal(await bb3.query("SENS:VOLT:RANG? (@103)"), "1");
    await picture(bb3, "mio168plus-overview");
    assert.deepEqual(await bb3.errors(), []);
});

test("mio168plus overview: the value and the range of an analog output", options("mio168plus"), async bb3 => {
    await waitForGui(bb3);
    const AOUT2 = [360, 367];
    const aout2 = async () => ({
        on: await bb3.queryInt("OUTP? (@108)"),
        mode: await bb3.query("SOUR:FUNC? (@108)"),
        voltage: await bb3.queryFloat("VOLT?"),
        voltageRange: await bb3.queryInt("SOUR:VOLT:RANG?"),
        current: await bb3.queryFloat("CURR?"),
        currentRange: await bb3.queryInt("SOUR:CURR:RANG?")
    });
    const press = async (...keys) => {
        for (const key of keys) {
            await touch(bb3, key);
        }
    };
    const OK = inKeypadWithRanges(KEYPAD_OK);
    const digits = text => [...text].map(ch => inKeypadWithRanges(KEYPAD[ch]));
    await bb3.write("INST:SEL (@108)");
    const atStart = await aout2();
    assert.equal(atStart.on, 0);

    // the whole tile
    await openKeypads(bb3, [280, 320, 164, 95], PAGE.NUMERIC_KEYPAD_WITH_RANGES);
    assert.deepEqual(await aout2(), atStart);

    // the range and the value of it, which the range before doesn't have
    await openKeypad(bb3, AOUT2, PAGE.NUMERIC_KEYPAD_WITH_RANGES);
    await press(keypadRange(V_0_TO_10), ...digits("7.5"));
    await picture(bb3, "keypad-with-ranges");
    assert.deepEqual(await aout2(), atStart, "nothing is set before OK");
    await press(OK);
    await mainPage(bb3, "OK");
    let now = await aout2();
    assert.deepEqual([now.on, now.mode], [1, "VOLT"]);
    assertNear(now.voltage, 7.5);
    const range10 = now.voltageRange;
    assert.notEqual(range10, atStart.voltageRange);

    // Cancel discards both
    await openKeypad(bb3, AOUT2, PAGE.NUMERIC_KEYPAD_WITH_RANGES);
    await press(keypadRange(V_PLUS_MINUS_5), ...digits("1"), inKeypadWithRanges(KEYPAD_CANCEL));
    await mainPage(bb3, "Cancel");
    assert.deepEqual(await aout2(), now);

    // only the range: the value is moved into it
    await openKeypad(bb3, AOUT2, PAGE.NUMERIC_KEYPAD_WITH_RANGES);
    await press(keypadRange(V_PLUS_MINUS_5), OK);
    await mainPage(bb3, "OK");
    now = await aout2();
    assertNear(now.voltage, 5);
    assert.notEqual(now.voltageRange, range10);

    // a range of the current, in mA
    await openKeypad(bb3, AOUT2, PAGE.NUMERIC_KEYPAD_WITH_RANGES);
    await press(keypadRange(MA_4_TO_20));
    await picture(bb3, "keypad-with-ranges-current");
    await press(...digits("12"), OK);
    await mainPage(bb3, "OK");
    now = await aout2();
    assert.deepEqual([now.on, now.mode], [1, "CURR"]);
    assertNear(now.current, 0.012);

    // the max key takes the range too
    await openKeypad(bb3, AOUT2, PAGE.NUMERIC_KEYPAD_WITH_RANGES);
    await press(keypadRange(V_0_TO_10), KEY_MAX);
    await mainPage(bb3, "max");
    now = await aout2();
    assert.deepEqual([now.on, now.mode, now.voltageRange], [1, "VOLT", range10]);
    assertNear(now.voltage, 10);

    // OFF, the value and its range stay
    await openKeypad(bb3, AOUT2, PAGE.NUMERIC_KEYPAD_WITH_RANGES);
    await press(keypadRange(OFF), OK);
    await mainPage(bb3, "OFF");
    assert.deepEqual(await aout2(), { ...now, on: 0 });
    assert.deepEqual(await bb3.errors(), []);
});

test("mio168plus overview: AOUT3 has no ranges", options("mio168plus"), async bb3 => {
    await waitForGui(bb3);
    await openKeypad(bb3, [534, 367], PAGE.NUMERIC_KEYPAD);
    await enterOnKeypad(bb3, "3");
    await mainPage(bb3, "OK");
    await bb3.write("INST:SEL (@109)");
    assertNear(await bb3.queryFloat("VOLT?"), 3);
    assert.deepEqual(await bb3.errors(), []);
});

test("bio2210 overview: the outputs", options("bio2210"), async bb3 => {
    await waitForGui(bb3);
    // DOUT2, SW3, PWM1 (on DOUT4)
    await touch(bb3, [column(1), 181]);
    await touch(bb3, [column(2), 447]);
    await touch(bb3, [130, 390]);
    await bb3.write("INST:SEL (@102)");
    assert.equal(await bb3.queryInt("SOUR:DIG:DATA?"), 2);
    assert.equal(await bb3.query("ROUT:CLOS? (@117:123)"), "0,0,1,0,0,0,0");
    assert.equal(await bb3.query("SOUR:PWM:STAT? (@113:116)"), "1,0,0,0");

    // the whole field of AOUT2
    await openKeypads(bb3, [452, 296, 336, 62], PAGE.NUMERIC_KEYPAD);
    await openKeypad(bb3, [620, 327], PAGE.NUMERIC_KEYPAD);
    await enterOnKeypad(bb3, "2.5");
    await mainPage(bb3, "OK");
    await bb3.write("INST:SEL (@112)");
    assertNear(await bb3.queryFloat("VOLT?"), 2.5);
    await picture(bb3, "bio2210-overview");
    assert.deepEqual(await bb3.errors(), []);
});
