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

// Basic checks of BB3+ with two DCP405+ modules, the layout of the coupling
// tests: identification, the time of the answers, slots, the power channels and
// SCPI errors.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { MENU_FILES, PAGE, USER_SWITCH_4, openMainMenu, touch, touchWindow, waitForPage } from "../lib/gui.mjs";

const slots = { 1: "dcp405plus", 2: "dcp405plus" };

// Runs the checks again until they pass: the state a command leads to is
// reached some time after the command returns.
async function eventually(checks, timeoutMs = 2000) {
    const end = performance.now() + timeoutMs;
    for (;;) {
        try {
            await checks();
            return;
        } catch (error) {
            if (!(error instanceof assert.AssertionError) || performance.now() >= end) {
                throw error;
            }
        }
        await sleep(10);
    }
}

test("identification", { slots }, async bb3 => {
    const [manufacturer, model] = (await bb3.query("*IDN?")).split(",");
    assert.equal(manufacturer, "Envox");
    assert.match(model, /^EEZ BB3\+/);
});

// The answer of the second query must not wait until the client acknowledges the
// first one: a client delays that by about 40 ms (TCP_NODELAY of the SCPI port).
test("two queries sent together are answered without a delay", { slots }, async (bb3, t) => {
    const times = [];
    for (let i = 0; i < 40; i++) {
        const start = performance.now();
        // the client sends *OPC? together with the query
        await bb3.query("*IDN?");
        times.push(performance.now() - start);
    }
    times.sort((a, b) => a - b);
    const median = times[times.length / 2];
    t.diagnostic(`median ${median.toFixed(1)} ms, max ${times.at(-1).toFixed(1)} ms`);
    assert.ok(median < 25, `median ${median.toFixed(1)} ms`);
});

test("slot models", { slots }, async bb3 => {
    assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 1"), "DCP405+");
    assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 2"), "DCP405+");
    assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 3"), "");
});

test("channels are independent", { slots }, async bb3 => {
    // in the simulator each slot has its own copy of the module library
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 5");
    await bb3.write("INST:SEL CH2");
    await bb3.write("VOLT 7");
    await bb3.write("INST:SEL CH1");
    assertNear(await bb3.queryFloat("VOLT?"), 5);
    await bb3.write("INST:SEL CH2");
    assertNear(await bb3.queryFloat("VOLT?"), 7);
});

test("out of range value is refused", { slots }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 5");
    await bb3.expectError("VOLT 100", -222);
    assertNear(await bb3.queryFloat("VOLT?"), 5);
});

test("undefined header", { slots }, async bb3 => {
    await bb3.expectError("NO:SUCH:COMMand", -113);
    assert.deepEqual(await bb3.errors(), []);
});

// a complete JPEG with the size of the display
function checkScreenshot(image) {
    assert.deepEqual([...image.subarray(0, 3)], [0xff, 0xd8, 0xff]);
    assert.deepEqual([...image.subarray(-2)], [0xff, 0xd9], "the end is missing");
    // the size is in the SOF0 segment: FFC0, length, precision, height, width
    const sof = image.indexOf(Buffer.from([0xff, 0xc0]));
    assert.ok(sof >= 0, "no SOF0 segment");
    const height = image.readUInt16BE(sof + 5);
    const width = image.readUInt16BE(sof + 7);
    assert.deepEqual([width, height], [800, 480]);
}

test("screenshot", { slots }, async bb3 => {
    checkScreenshot(await bb3.screenshot());
});

// A BMP file of random pixels, the same every time: the most details a picture can have.
function noiseBmp(width, height) {
    const HEADERS_SIZE = 54;
    const bmp = Buffer.alloc(HEADERS_SIZE + width * 3 * height);
    bmp.write("BM", 0, "latin1");
    bmp.writeUInt32LE(bmp.length, 2);
    bmp.writeUInt32LE(HEADERS_SIZE, 10);
    bmp.writeUInt32LE(40, 14); // the size of the second header
    bmp.writeInt32LE(width, 18);
    bmp.writeInt32LE(height, 22);
    bmp.writeUInt16LE(1, 26); // planes
    bmp.writeUInt16LE(24, 28); // bits per pixel
    let random = 1;
    for (let i = HEADERS_SIZE; i < bmp.length; i++) {
        random = (Math.imul(random, 1103515245) + 12345) >>> 0;
        bmp[i] = random >>> 16;
    }
    return bmp;
}

// the folder Screenshots of the Files page, sorted by name, and the only file in it
const SCREENSHOTS_FOLDER = [299, 310];
const FIRST_FILE = [300, 94];
const FILE_MENU_OPEN = [373, 144];

const pictureWithManyDetails = {
    slots: {},
    simOnly: true,
    beforeStart: stateDir => {
        const storage = path.join(stateDir, "storage");
        // user switch 4 takes a screenshot (persist_conf::USER_SWITCH_ACTION_SCREENSHOT)
        fs.appendFileSync(path.join(storage, "config.txt"), "[file_manager]\n\tsortFilesOption=0\n[user_switch]\n\taction4=6\n");
        fs.mkdirSync(path.join(storage, "Screenshots"), { recursive: true });
        fs.writeFileSync(path.join(storage, "Screenshots", "noise.bmp"), noiseBmp(800, 480));
    }
};

test("screenshot of a picture with many details", pictureWithManyDetails, async bb3 => {
    await openMainMenu(bb3);
    await touch(bb3, MENU_FILES);
    await waitForPage(bb3, page => page === PAGE.FILE_MANAGER, "the file manager");
    await touch(bb3, SCREENSHOTS_FOLDER);
    await touch(bb3, FIRST_FILE);
    await waitForPage(bb3, page => page === PAGE.FILE_MENU, "the menu of the picture");
    await touch(bb3, FILE_MENU_OPEN);
    await waitForPage(bb3, page => page === PAGE.IMAGE_VIEW, "the picture");

    // much bigger than any screenshot of the pages
    const MIN_SIZE = 400 * 1024;
    await eventually(async () => {
        const image = await bb3.screenshot();
        assert.ok(image.length >= MIN_SIZE, `${image.length} bytes`);
        checkScreenshot(image);
    }, 10000);

    // saved in a file
    await touchWindow(bb3, USER_SWITCH_4);
    await eventually(() => {
        const folder = path.join(bb3.sim.stateDir, "storage", "Screenshots");
        const files = fs.readdirSync(folder).filter(name => name.endsWith(".jpg"));
        assert.equal(files.length, 1);
        const image = fs.readFileSync(path.join(folder, files[0]));
        assert.ok(image.length >= MIN_SIZE, `${image.length} bytes in the file`);
        checkScreenshot(image);
    }, 10000);
    assert.deepEqual(await bb3.errors(), []);
});

for (const [load, mode, voltage, current] of [
    [10, "CV", 5, 0.5], // 5 V across 10 ohm: 0.5 A, below the 1 A limit
    [2, "CC", 2, 1], // 5 V across 2 ohm would be 2.5 A: limited to 1 A
]) {
    test(`simulated load ${load} ohm`, { slots, simOnly: true }, async bb3 => {
        await bb3.write("INST:SEL CH1");
        await bb3.write("VOLT 5");
        await bb3.write("CURR 1");
        await bb3.write(`SIMU:LOAD ${load}`);
        await bb3.write("OUTP ON");
        // the module turns the output on at the next sync pulse and then ramps
        // the voltage and the current up: for some milliseconds the mode is CV
        await eventually(async () => {
            assert.equal(await bb3.queryStr("OUTP:MODE?"), mode);
            assertNear(await bb3.queryFloat("MEAS:VOLT?"), voltage, { abs: 0.01 });
            assertNear(await bb3.queryFloat("MEAS:CURR?"), current, { abs: 0.01 });
        });
    });
}
