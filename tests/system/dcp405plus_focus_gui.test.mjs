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

// The encoder focus on the DCP405+ slot view (vertical) stays on the set field
// when the output turns on or off. The first touch of a field focuses it, the
// second opens the keypad: the keypad only opens if the field still has the
// focus after the output change. Without the keypad the digit touches land on
// the slot view and the current doesn't change.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { enterOnKeypad, touch } from "../lib/gui.mjs";

const options = { slots: { 1: "dcp405plus" }, simOnly: true };

// display coordinates, slot 1
const I_SET = [132, 445];

for (const [from, to] of [["OFF", "ON"], ["ON", "OFF"]]) {
    test(`slot view: I SET keeps the focus when the output turns ${to.toLowerCase()}`, options, async bb3 => {
        // the first touch after the start can be lost while the GUI starts
        await sleep(3000);
        await bb3.write("INST:SEL CH1");
        await bb3.write(`OUTP ${from}`);
        await sleep(1000);

        await touch(bb3, I_SET);
        await bb3.write(`OUTP ${to}`);
        await sleep(1000);
        await touch(bb3, I_SET);
        await enterOnKeypad(bb3, "1");

        assertNear(await bb3.queryFloat("CURR?"), 1);
        assert.equal(await bb3.query("OUTP?"), to == "ON" ? "1" : "0");
        assert.deepEqual(await bb3.errors(), []);
    });
}
