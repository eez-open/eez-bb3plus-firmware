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

// The DCP405+ current limit and the 50 mA range: the low range lowers the
// limit in use to 50 mA, the limit the user set (GUI, SCPI) is kept and is in
// use again after BEST or 5 A. The profile saves the limit the user set
// (field ch_i_limit), the GUI and SCPI show the limit in use (field
// ch_i_limit_in_use, CURRent:LIMit?). The set current stays lowered.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { enterOnKeypad, touch } from "../lib/gui.mjs";

const options = { slots: { 1: "dcp405plus" }, simOnly: true };

const SCPI_ERROR_DATA_OUT_OF_RANGE = -222;

// display coordinates, slot 1 (vertical slot view)
const I_SET = [132, 445];

// a module page sets the field: it reaches the module in the next frames
async function setFieldAsPage(bb3, field, value, slot = 1) {
    await bb3.write(`DEBU:MOD:FIEL ${slot},"${field}",${value}`);
    await sleep(200);
}

// the value BB3+ has, after the module sent the changes
async function field(bb3, name, slot = 1) {
    await sleep(200);
    return bb3.queryFloat(`DEBU:MOD:FIEL? ${slot},"${name}"`);
}

async function limits(bb3) {
    return {
        scpi: await bb3.queryFloat("CURR:LIM?"),
        inUse: await field(bb3, "ch_i_limit_in_use"),
        user: await field(bb3, "ch_i_limit")
    };
}

function assertLimits(actual, inUse, user) {
    assertNear(actual.scpi, inUse, { abs: 1e-6 });
    assertNear(actual.inUse, inUse, { abs: 1e-6 });
    assertNear(actual.user, user, { abs: 1e-6 });
}

test("dcp405+ current limit: back after the 50 mA range", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("CURR:LIM 3");
    await bb3.write("CURR 2");
    assertLimits(await limits(bb3), 3, 3);

    await bb3.write("SENS:CURR:RANG 0.05");
    assertLimits(await limits(bb3), 0.05, 3);
    assertNear(await bb3.queryFloat("CURR?"), 0.05, { abs: 1e-6 });

    // the limit comes back, the set current stays lowered
    await bb3.write("SENS:CURR:RANG 5");
    assertLimits(await limits(bb3), 3, 3);
    assertNear(await bb3.queryFloat("CURR?"), 0.05, { abs: 1e-6 });

    await bb3.write("SENS:CURR:RANG 0.05");
    assertLimits(await limits(bb3), 0.05, 3);
    await bb3.write("SENS:CURR:RANG BEST");
    assertLimits(await limits(bb3), 3, 3);

    await bb3.write("*RST");
    assertLimits(await limits(bb3), 5, 5);
});

test("dcp405+ current limit: a limit set in the 50 mA range is the user's limit", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("CURR:LIM 3");
    await bb3.write("SENS:CURR:RANG 0.05");

    await bb3.expectError("CURR:LIM 0.1", SCPI_ERROR_DATA_OUT_OF_RANGE);
    assertLimits(await limits(bb3), 0.05, 3);

    await bb3.write("CURR:LIM 0.02");
    assertLimits(await limits(bb3), 0.02, 0.02);
    await bb3.write("SENS:CURR:RANG 5");
    assertLimits(await limits(bb3), 0.02, 0.02);

    // MAX in the 50 mA range is 50 mA
    await bb3.write("CURR:LIM 3");
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("CURR:LIM MAX");
    await bb3.write("SENS:CURR:RANG BEST");
    assertLimits(await limits(bb3), 0.05, 0.05);
});

// The max of the 50 mA range is the float of 0.05: 50 mA is not above it
test("dcp405+ current limit: exactly 50 mA in the 50 mA range", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("CURR:LIM 0.05");
    await bb3.write("CURR 0.05");
    assert.deepEqual(await bb3.errors(), []);
    assertLimits(await limits(bb3), 0.05, 0.05);
    assertNear(await bb3.queryFloat("CURR?"), 0.05, { abs: 1e-6 });
});

test("dcp405+ current limit: 50 mA on the keypad in the 50 mA range", options, async bb3 => {
    // the first touch after the start can be lost while the GUI starts
    await sleep(3000);
    await bb3.write("INST CH1");
    await bb3.write("CURR 0.01");
    await bb3.write("SENS:CURR:RANG 0.05");
    await sleep(500);

    // the first touch focuses I SET, the second opens the keypad (in mA)
    await touch(bb3, I_SET);
    await touch(bb3, I_SET);
    await enterOnKeypad(bb3, "50");

    assertNear(await bb3.queryFloat("CURR?"), 0.05, { abs: 1e-6 });
    assert.deepEqual(await bb3.errors(), []);
});

test("dcp405+ current limit: the GUI sets the limit in use", options, async bb3 => {
    await bb3.write("INST CH1");
    await setFieldAsPage(bb3, "ch_i_limit_in_use", 3);
    assertLimits(await limits(bb3), 3, 3);

    await bb3.write("SENS:CURR:RANG 0.05");
    assertLimits(await limits(bb3), 0.05, 3);

    await setFieldAsPage(bb3, "ch_i_limit_in_use", 0.03);
    assertLimits(await limits(bb3), 0.03, 0.03);

    // the page allows at most ch_i_max_limit, the module clamps to it
    await setFieldAsPage(bb3, "ch_i_limit_in_use", 1);
    assertLimits(await limits(bb3), 0.05, 0.05);
    await bb3.write("SENS:CURR:RANG 5");
    assertLimits(await limits(bb3), 0.05, 0.05);
});

test("dcp405+ current limit: the profile saves the user's limit", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("CURR:LIM 3");
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("CURR 0.04");
    await bb3.write("*SAV 1");

    const file = path.join(bb3.sim.stateDir, "storage", "Profiles", "1.profile");
    let text = "";
    for (let i = 0; i < 50 && !/\bch_i_limit=/.test(text); i++) {
        await sleep(100);
        text = fs.existsSync(file) ? fs.readFileSync(file, "utf8") : "";
    }
    assert.match(text, /\tch_i_limit=3\n/);
    assert.doesNotMatch(text, /ch_i_limit_in_use/);

    await bb3.write("*RST");
    assertLimits(await limits(bb3), 5, 5);

    await bb3.write("*RCL 1");
    await sleep(500);
    assertNear(await bb3.queryFloat("SENS:CURR:RANG?"), 0.05);
    assertLimits(await limits(bb3), 0.05, 3);
    assertNear(await bb3.queryFloat("CURR?"), 0.04, { abs: 1e-6 });

    await bb3.write("SENS:CURR:RANG 5");
    assertLimits(await limits(bb3), 3, 3);
    assertNear(await bb3.queryFloat("CURR?"), 0.04, { abs: 1e-6 });
});

test("dcp405+ current limit: back after a list in the 50 mA range", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("CURR:LIM 3");
    // BEST: the list's max current fixes the range for the execution
    await bb3.write("LIST:VOLT 1,2");
    await bb3.write("LIST:CURR 0.01,0.02");
    await bb3.write("LIST:DWEL 1");
    await bb3.write("LIST:COUN 1");
    await bb3.write("VOLT:MODE LIST");
    await bb3.write("CURR:MODE LIST");
    await bb3.write("TRIG:SOUR BUS");
    await bb3.write("INIT");
    await bb3.write("*TRG");
    await sleep(500);
    assertNear(await bb3.queryFloat("CURR:LIM?"), 0.05, { abs: 1e-6 });
    assertNear(await field(bb3, "ch_i_limit"), 3, { abs: 1e-6 });

    await sleep(2500);
    assert.equal(await bb3.queryStr("SENS:CURR:RANG?"), "BEST");
    assertLimits(await limits(bb3), 3, 3);
});

test("dcp405+ current limit: tracking copies the limit the GUI sets", { slots: { 1: "dcp405plus", 2: "dcp405plus" }, simOnly: true }, async bb3 => {
    await bb3.write("OUTP:TRAC (@101,201)");
    await setFieldAsPage(bb3, "ch_i_limit_in_use", 2.5, 1);
    for (const slot of [1, 2]) {
        assertNear(await field(bb3, "ch_i_limit_in_use", slot), 2.5, { abs: 1e-6 });
        assertNear(await field(bb3, "ch_i_limit", slot), 2.5, { abs: 1e-6 });
    }
});
