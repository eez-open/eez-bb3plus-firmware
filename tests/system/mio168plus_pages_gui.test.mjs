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

// The pages of the MIO168+ (module-mio168plus.eez-project), driven by touches
// (SIMUlator:TOUCH). A flow error resets the module, so its settings are lost then.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { openSlotSettings, touch, waitForGui } from "../lib/gui.mjs";

// display coordinates
const BACK = [34, 452];
// the settings of the slot
const AOUT1 = [307, 80];
const DIGITAL_OUTPUTS = [600, 172];
// the digital outputs page, trigger mode of DOUT5 and its second item
const DOUT5_TRIGGER_MODE = [256, 328];
const FUNCTION_GENERATOR_ITEM = [256, 442];

// The page of an analog output keeps its watch of the trigger mode after it is closed
test("mio168plus pages: a digital output after the page of an analog output", { slots: { 2: "mio168plus" }, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    await bb3.write("INST:SEL (@202)");
    await openSlotSettings(bb3, 2);
    await touch(bb3, AOUT1);
    await touch(bb3, BACK);
    await touch(bb3, DIGITAL_OUTPUTS);
    await touch(bb3, DOUT5_TRIGGER_MODE);
    await touch(bb3, FUNCTION_GENERATOR_ITEM);
    // longer than the module needs for its reset
    await sleep(500);
    assert.equal(await bb3.queryStr("SOUR:DIG:MODE? 5"), "FUNC");
    assert.deepEqual(await bb3.errors(), []);
});
