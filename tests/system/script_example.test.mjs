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

// The example Python script scripts/demo-py-script (a voltage ramp on channel 1
// of the module in slot 1) on the Demo PSU. It uses the built .res of the
// repository: tests/scripts/make.mjs --build after a change of the project.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { REPO_ROOT, assertNear, test } from "../lib/bb3test.mjs";
import { enterOnKeypad, touch } from "../lib/gui.mjs";

const EXAMPLE = path.join(REPO_ROOT, "scripts", "demo-py-script");
const SCRIPT_PATH = "/Scripts/demo-py-script.py";

// display coordinates of the example's page and of the yes/no dialog
const START = [124, 424];
const STOP = [348, 424];
const EXIT = [716, 40];
const TO = [350, 224]; // opens the keypad
const OUTPUT = [726, 288];
const NO = [428, 284];
const YES = [556, 284];

const options = {
    slots: { 1: "demo-psu" },
    simOnly: true,
    beforeStart: stateDir => {
        const scripts = path.join(stateDir, "storage", "Scripts");
        fs.mkdirSync(scripts, { recursive: true });
        for (const file of ["demo-py-script.py", "demo-py-script.res"]) {
            fs.copyFileSync(path.join(EXAMPLE, file), path.join(scripts, file));
        }
    }
};

async function waitFor(condition, timeoutMs = 10000) {
    for (let waited = 0; waited < timeoutMs; waited += 100) {
        if (await condition()) {
            return;
        }
        await sleep(100);
    }
    assert.fail("timeout");
}

async function channelQuery(bb3, query) {
    await bb3.write("INST CH1");
    return bb3.query(query);
}

const voltage = async bb3 => parseFloat(await channelQuery(bb3, "VOLT?"));
const outputOn = async bb3 => (await channelQuery(bb3, "OUTP?")) === "1";

// runs the script and waits until its GUI is shown (the first touch after the
// start of the simulator can be lost while the GUI starts)
async function runExample(bb3) {
    await sleep(2000);
    await bb3.write(`SCR:RUN "${SCRIPT_PATH}"`);
    await sleep(1500);
    assert.equal(await bb3.queryStr("SCR:RUN?"), SCRIPT_PATH);
}

async function waitForEnd(bb3) {
    await waitFor(async () => (await bb3.queryStr("SCR:RUN?")) === "");
}

test("example script: the ramp, Exit turns the output off", options, async bb3 => {
    await runExample(bb3);

    // To: 4 V on the keypad (the first touch gives the field the focus, the
    // second opens the keypad); From 1 V, 9 steps of 0.5 s
    await touch(bb3, TO);
    await touch(bb3, TO);
    await enterOnKeypad(bb3, "4");

    await touch(bb3, START);
    await touch(bb3, YES); // turn the output on
    await waitFor(() => outputOn(bb3), 3000);
    // the steps of 1/3 V on the way to 4 V
    const seen = new Set();
    await waitFor(async () => {
        const u = await voltage(bb3);
        seen.add(u.toFixed(2));
        return u == 4;
    });
    assert.ok(seen.size >= 4, [...seen].join(" "));
    for (const u of seen) {
        assert.ok(u >= 1 && u <= 4, u);
    }

    await touch(bb3, EXIT);
    await waitForEnd(bb3);
    assert.equal(await outputOn(bb3), false);
    assert.deepEqual(await bb3.errors(), []);
});

test("example script: No, the output switch, Stop, SCRipt:STOP turns the output off", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("VOLT 2");
    await runExample(bb3);

    // the answer No leaves the output off
    await touch(bb3, START);
    await touch(bb3, NO);
    await sleep(1000);
    assert.equal(await outputOn(bb3), false);
    assertNear(await voltage(bb3), 2);

    // the switch (a change of a variable)
    await touch(bb3, OUTPUT);
    await waitFor(() => outputOn(bb3), 3000);
    await touch(bb3, OUTPUT);
    await waitFor(async () => !(await outputOn(bb3)), 3000);

    // Stop keeps the voltage of the step
    await touch(bb3, START);
    await touch(bb3, YES);
    await waitFor(async () => (await voltage(bb3)) > 2, 3000);
    await touch(bb3, STOP);
    await sleep(300);
    const stopped = await voltage(bb3);
    assert.ok(stopped < 10);
    await sleep(1500);
    assertNear(await voltage(bb3), stopped);
    assert.equal(await outputOn(bb3), true);

    // the cleanup of the script (finally) runs after the stop
    await bb3.write("SCR:STOP");
    await waitForEnd(bb3);
    assert.equal(await outputOn(bb3), false);
    assert.deepEqual(await bb3.errors(), []);
});
