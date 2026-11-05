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

// The encoder focus on the MIO168+ slot view (horizontal) stays on the AOUT2
// set field when its mode changes between current and voltage. A lost focus
// goes to the first field, AOUT1, so AOUT1 is on and AOUT2 is the field that
// is tested. The first touch of a field focuses it, the second opens the
// keypad: the keypad only opens if the field still has the focus after the
// mode change. Without the keypad the digit touches land on the empty slots
// and the level doesn't change.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { enterOnKeypad, touch } from "../lib/gui.mjs";

const options = {
    slots: { 1: "mio168plus" },
    simOnly: true,
    // the horizontal slot views (3 rows)
    beforeStart: stateDir => {
        fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[slot_view]\n\tlayout=2\n");
    }
};

// display coordinates, slot 1
const AOUT2_SET = [577, 94];

for (const [from, to, keypad, query, expected] of [
    ["VOLT", "CURR", "10", "CURR?", 0.01], // the current keypad is in mA
    ["CURR", "VOLT", "2", "VOLT?", 2],
]) {
    test(`slot view: AOUT2 keeps the focus when its mode changes to ${to}`, options, async bb3 => {
        // the first touch after the start can be lost while the GUI starts
        await sleep(3000);
        await bb3.write("OUTP ON,(@107,108)");
        await bb3.write(`SOUR:FUNC ${from},(@108)`);
        await sleep(1000);

        await touch(bb3, AOUT2_SET);
        await bb3.write(`SOUR:FUNC ${to},(@108)`);
        await sleep(1000);
        await touch(bb3, AOUT2_SET);
        await enterOnKeypad(bb3, keypad);

        await bb3.write("INST:SEL (@108)");
        assertNear(await bb3.queryFloat(query), expected);
        assert.equal(await bb3.query("SOUR:FUNC? (@108)"), to);
        assert.deepEqual(await bb3.errors(), []);
    });
}
