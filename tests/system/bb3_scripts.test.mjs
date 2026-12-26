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

// The scripts of the folder scripts (Python scripts and EEZ Flow apps, see
// scripts/README.md) on DCP405+ modules: each one is run, touched like a
// user does, and its effect on the instrument checked. They use the built
// .res and .app files of the repository.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { REPO_ROOT, assertNear, test } from "../lib/bb3test.mjs";
import { enterOnKeypad, touch, waitForGui } from "../lib/gui.mjs";

const SCRIPTS = path.join(REPO_ROOT, "scripts");

// the page bar: Back (the script or the app ends)
const BACK = [34, 452];
// the text keyboard
const KEY = { b: [366, 342], d: [231, 278], 1: [97, 150] };
const TEXT_OK = [677, 406];

// options of a test: the modules and the files copied into /Scripts
function options(slots, files) {
    return {
        slots: Object.fromEntries(slots.map((module, index) => [index + 1, module])),
        simOnly: true,
        beforeStart: stateDir => {
            const scripts = path.join(stateDir, "storage", "Scripts");
            fs.mkdirSync(scripts, { recursive: true });
            fs.mkdirSync(path.join(stateDir, "storage", "Recordings"), { recursive: true });
            for (const file of files) {
                fs.copyFileSync(path.join(SCRIPTS, file), path.join(scripts, path.basename(file)));
            }
        }
    };
}

// the files of a Python script with a GUI: the script and the GUI
const files = (folder, name) => [`${folder}/${name}.py`, `${folder}/${name}.res`];

async function waitFor(condition, timeoutMs = 10000) {
    for (let waited = 0; waited < timeoutMs; waited += 200) {
        if (await condition()) {
            return;
        }
        await sleep(200);
    }
    assert.fail("timeout");
}

// runs the script after the start of the GUI and waits until it shows its GUI
async function run(bb3, file) {
    await waitForGui(bb3);
    await bb3.write(`SCR:RUN "/Scripts/${file}"`);
    await sleep(2500);
    assert.equal(await bb3.queryStr("SCR:RUN?"), `/Scripts/${file}`);
}

const running = async bb3 => (await bb3.queryStr("SCR:RUN?")) !== "";

async function waitForEnd(bb3, timeoutMs = 10000) {
    await waitFor(async () => !(await running(bb3)), timeoutMs);
}

async function channelQuery(bb3, channel, query) {
    await bb3.write(`INST CH${channel}`);
    return bb3.query(query);
}

// the files of /Recordings: "<name>,<type>,<size>",...
async function recordings(bb3) {
    return bb3.query('MMEM:CAT? "/Recordings"');
}

async function typeText(bb3, text) {
    for (const ch of text) {
        await touch(bb3, KEY[ch]);
    }
    await touch(bb3, TEXT_OK);
}

test("Hello World: sets the voltage of channel 1", options(["dcp405plus"], files("Hello World", "Hello World")), async bb3 => {
    await run(bb3, "Hello World.py");
    // Voltage: the first touch selects it, the second opens the keypad
    await touch(bb3, [400, 70]);
    await touch(bb3, [400, 70]);
    await enterOnKeypad(bb3, "12.5");
    await touch(bb3, [400, 182]); // Set voltage
    await waitForEnd(bb3);
    assertNear(parseFloat(await channelQuery(bb3, 1, "VOLT?")), 12.5, { abs: 1e-3 });
    assert.deepEqual(await bb3.errors(), []);
});

for (const [folder, input] of [
    ["Voltage Divider Calculator", [560, 134]],
    ["Parallel and Series Calculator", [560, 198]],
    ["Op-Amp Calculator", [560, 198]]
]) {
    test(`${folder}: a value on the keypad, Back ends it`, options(["dcp405plus"], files(folder, folder)), async bb3 => {
        await run(bb3, `${folder}.py`);
        await touch(bb3, input);
        await enterOnKeypad(bb3, "10");
        assert.ok(await running(bb3));
        await touch(bb3, BACK);
        await waitForEnd(bb3);
        assert.deepEqual(await bb3.errors(), []);
    });
}

test("Curve Tracer: records, Stop restores the settings", options(["dcp405plus", "dcp405plus"], files("Curve Tracer", "Curve Tracer")), async bb3 => {
    await run(bb3, "Curve Tracer.py");
    await touch(bb3, [560, 134]); // Name
    await typeText(bb3, "b");
    await touch(bb3, [401, 340]); // Start: the recording view over the GUI
    await sleep(3000);
    assert.equal(await bb3.query("INST:COUP:TRAC?"), "CGND");
    await touch(bb3, BACK); // back to the GUI, the measurement goes on
    await touch(bb3, [401, 340]); // Stop
    await waitFor(async () => (await bb3.query("INST:COUP:TRAC?")) == "NONE");
    assert.ok(await running(bb3));
    assert.match(await recordings(bb3), /"b\.dlog,/);
    await touch(bb3, BACK);
    await waitForEnd(bb3);
    assert.deepEqual(await bb3.errors(), []);
});

test("Diode Tester: the breakdown voltage of a 1 kOhm load", options(["dcp405plus", "dcp405plus"], files("Diode Tester", "Diode Tester")), async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SIMU:LOAD 1000");
    await run(bb3, "Diode Tester.py");
    await touch(bb3, [560, 70]); // Name
    await typeText(bb3, "d1");
    await touch(bb3, [402, 252]); // Start
    // 10 mA at 10 V: 100 steps of 0.1 V, in series until the settings are
    // restored at the end
    await waitFor(async () => /"d1\.dlog,/.test(await recordings(bb3)) && (await bb3.query("INST:COUP:TRAC?")) == "NONE", 30000);
    assert.ok(await running(bb3));
    await touch(bb3, BACK);
    await waitForEnd(bb3);
    assert.deepEqual(await bb3.errors(), []);
});

test("CapReform: a reform of 10 s, the settings restored at the end", options(["dcp405plus", "dcp405plus"], files("CapReform", "CapReform")), async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SIMU:LOAD 1000");
    await run(bb3, "CapReform.py");
    assert.equal(await bb3.query("INST:COUP:TRAC?"), "SER");
    // Reform time: 10 s
    await touch(bb3, [200, 198]);
    await touch(bb3, [200, 198]);
    await enterOnKeypad(bb3, "10");
    await touch(bb3, [86, 270]); // Start
    await sleep(3000);
    assert.equal(await channelQuery(bb3, 1, "OUTP?"), "1");
    await waitFor(async () => (await channelQuery(bb3, 1, "OUTP?")) == "0", 30000);
    assert.match(await recordings(bb3), /"ReformCap\.dlog,/);
    await touch(bb3, BACK);
    await waitForEnd(bb3);
    assert.equal(await bb3.query("INST:COUP:TRAC?"), "NONE");
    assert.deepEqual(await bb3.errors(), []);
});

test("Output Stepper: the steps, the output", options(["dcp405plus"], files("Output Stepper", "Output Stepper")), async bb3 => {
    await run(bb3, "Output Stepper.py");
    for (let i = 0; i < 3; i++) {
        await touch(bb3, [332, 254]); // +1 V
    }
    await touch(bb3, [596, 254]); // +0.1 A
    await touch(bb3, [400, 358]); // Output
    await sleep(500);
    assertNear(parseFloat(await channelQuery(bb3, 1, "VOLT?")), 3, { abs: 1e-3 });
    assertNear(parseFloat(await channelQuery(bb3, 1, "CURR?")), 0.1, { abs: 1e-4 });
    assert.equal(await channelQuery(bb3, 1, "OUTP?"), "1");
    await touch(bb3, BACK);
    await waitForEnd(bb3);
    assert.deepEqual(await bb3.errors(), []);
});

test("Voltage Stepper: Next, a step, the settings file", options(["dcp405plus", "dcp405plus"], files("Voltage Stepper", "Voltage Stepper")), async bb3 => {
    await run(bb3, "Voltage Stepper.py");
    assertNear(parseFloat(await channelQuery(bb3, 1, "VOLT?")), 1.1, { abs: 1e-3 });
    await touch(bb3, [700, 206]); // Next
    assertNear(parseFloat(await channelQuery(bb3, 1, "VOLT?")), 2.2, { abs: 1e-3 });
    await touch(bb3, [48, 274]); // step 5
    assertNear(parseFloat(await channelQuery(bb3, 1, "VOLT?")), 5.5, { abs: 1e-3 });
    assertNear(parseFloat(await channelQuery(bb3, 1, "CURR?")), 0.5, { abs: 1e-4 });
    await touch(bb3, BACK);
    await waitForEnd(bb3);
    assert.match(await bb3.query('MMEM:CAT? "/Scripts"'), /"Voltage Stepper\.json,/);
    assert.deepEqual(await bb3.errors(), []);
});

test("DIB2 Test Board: the simulated board, the LEDs, a sequence", options(["dcp405plus"], files("DIB2 Test Board", "DIB2 Test Board")), async bb3 => {
    await run(bb3, "DIB2 Test Board.py");
    await touch(bb3, [458, 84]); // LED2
    await touch(bb3, [734, 84]); // LED5
    // Frequency has the focus of the encoder, so one touch opens the keypad
    await touch(bb3, [500, 320]);
    await enterOnKeypad(bb3, "20");
    await touch(bb3, [600, 384]); // Run
    await sleep(2000);
    await touch(bb3, [550, 84]); // LED3 ends the sequence
    // an exception in a handler would have ended the script
    assert.ok(await running(bb3));
    await touch(bb3, BACK);
    await waitForEnd(bb3);
    assert.deepEqual(await bb3.errors(), []);
});

test("DC Power: channel 2, the voltage, the output", options(["dcp405plus", "dcp405plus"], ["DC Power App/DC Power.app"]), async bb3 => {
    await run(bb3, "DC Power.app");
    await touch(bb3, [168, 30]); // CH2
    await touch(bb3, [400, 246]); // Voltage
    await enterOnKeypad(bb3, "12");
    await touch(bb3, [400, 374]); // Output
    await sleep(500);
    assertNear(parseFloat(await channelQuery(bb3, 2, "VOLT?")), 12, { abs: 1e-3 });
    assert.equal(await channelQuery(bb3, 2, "OUTP?"), "1");
    assert.equal(await channelQuery(bb3, 1, "OUTP?"), "0");
    await touch(bb3, BACK);
    await waitForEnd(bb3);
    assert.deepEqual(await bb3.errors(), []);
});

test("Relay loop test: the loop, Back turns the output off", options(["dcp405plus"], ["Relay loop test/relay loop test.app"]), async bb3 => {
    await run(bb3, "relay loop test.app");
    assert.equal(await bb3.query("SYST:DIG:OUTP:DATA? 4"), "1");
    await touch(bb3, [74, 270]); // Start
    // the coil voltage goes on and off
    const seen = new Set();
    await waitFor(async () => {
        seen.add(parseFloat(await channelQuery(bb3, 1, "VOLT?")).toFixed(1));
        return seen.has("4.5") && seen.has("0.0");
    });
    await touch(bb3, [198, 270]); // Stop
    await touch(bb3, BACK);
    await waitForEnd(bb3);
    assert.equal(await channelQuery(bb3, 1, "OUTP?"), "0");
    assert.equal(await bb3.query("SYST:DIG:OUTP:DATA? 4"), "0");
    assert.deepEqual(await bb3.errors(), []);
});

test("list-digital-input: the digital inputs step the voltage", options(["dcp405plus"], ["list-digital-input.py"]), async bb3 => {
    await run(bb3, "list-digital-input.py");
    await bb3.write("INST CH1");
    await bb3.write("SIMU:PIN1 1");
    await waitFor(async () => parseFloat(await bb3.query("VOLT?")) == 2);
    await bb3.write("SIMU:PIN1 0");
    await bb3.write("SIMU:PIN2 1");
    await waitFor(async () => parseFloat(await bb3.query("VOLT?")) == 1);
    await bb3.write("SCR:STOP");
    await waitForEnd(bb3);
    assert.deepEqual(await bb3.errors(), []);
});

test("transfer-curve (NPN): records the curve", options(["dcp405plus", "dcp405plus"], ["transfer-curve (NPN).py"]), async bb3 => {
    await run(bb3, "transfer-curve (NPN).py");
    await typeText(bb3, "b"); // the device name
    await waitForEnd(bb3, 60000);
    assert.match(await recordings(bb3), /"b-transfer\.dlog,/);
    assert.equal(await bb3.query("INST:COUP:TRAC?"), "NONE");
    assert.deepEqual(await bb3.errors(), []);
});
