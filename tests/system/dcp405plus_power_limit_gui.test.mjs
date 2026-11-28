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

// The max of the U SET and I SET inputs of the DCP405+ slot view keeps U * I
// within the power limit. With a power limit of 0 W and the other set value 0
// it is the voltage or current limit (U * 0 A is 0 W): the keypad refuses a
// value above the limit and takes one below it. Without the guard in the max
// expression it was 0 / 0, NaN, and the keypad took any value.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { KEYPAD_CANCEL, PAGE, activePage, enterOnKeypad, touch, waitForGui } from "../lib/gui.mjs";

const options = { slots: { 1: "dcp405plus" }, simOnly: true };

// display coordinates, slot 1
const U_SET = [132, 386];
const I_SET = [132, 445];
// the Close button of the error toast above the keypad ("Value is greater
// than ...")
const TOAST_CLOSE = [400, 265];

// the first touch of a field focuses it, a touch of the focused field opens
// the keypad
async function openKeypad(bb3, field) {
    await touch(bb3, field);
    if (await activePage(bb3) !== PAGE.NUMERIC_KEYPAD) {
        await touch(bb3, field);
    }
    assert.equal(await activePage(bb3), PAGE.NUMERIC_KEYPAD);
}

for (const { name, field, other, query, tooHigh, valid } of [
    { name: "U SET", field: U_SET, other: "CURR 0", query: "VOLT?", tooHigh: "50", valid: 12 },
    { name: "I SET", field: I_SET, other: "VOLT 0", query: "CURR?", tooHigh: "6", valid: 2 }
]) {
    test(`slot view: ${name} with a power limit of 0 W, the other set value 0: the max is the limit`, options, async bb3 => {
        await waitForGui(bb3);
        await bb3.write("INST:SEL CH1");
        await bb3.write("POW:LIM 0");
        await bb3.write(other);
        await sleep(1000);

        // refused: an error toast above the keypad, the value unchanged
        await openKeypad(bb3, field);
        await enterOnKeypad(bb3, tooHigh);
        assertNear(await bb3.queryFloat(query), 0);
        await touch(bb3, TOAST_CLOSE);
        assert.equal(await activePage(bb3), PAGE.NUMERIC_KEYPAD);
        await touch(bb3, KEYPAD_CANCEL);

        await openKeypad(bb3, field);
        await enterOnKeypad(bb3, String(valid));
        assertNear(await bb3.queryFloat(query), valid);
        assert.deepEqual(await bb3.errors(), []);
    });
}
