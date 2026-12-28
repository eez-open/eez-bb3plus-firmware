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

// The system update page (src/bb3/system_update), driven by touches. The
// simulator's firmware upload (platform/simulator/firmware_upload.cpp) only
// goes through the steps, so these tests check the steps around it: the reset
// of the modules, the stop and the resync of the communication, profile 0.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, newRunDir, test } from "../lib/bb3test.mjs";
import { DCP405PLUS, DCP405PLUS_H523, MIO168PLUS, moduleFile } from "../lib/firmware.mjs";
import { INTERNAL_PAGE, MENU_SETTINGS, activePage, openMainMenu, touch } from "../lib/gui.mjs";
import { picture } from "../lib/slot_tiles.mjs";

// display coordinates
const SETTINGS_SYSTEM_INFO = [694, 365];
const SYSTEM_INFO_SYSTEM_UPDATE = [556, 452];
const UPDATE_SYSMCU = [400, 136];
const UPDATE_SLOT_1 = [400, 311];
const UPDATE_SLOT_2 = [400, 376];
// the files in the Updates folder, sorted by the name
const FILE_MODULE = [160, 125];
const FILE_SYSMCU = [160, 184];
const FILE_BROWSER_SELECT = [680, 422];
const DIALOG_YES = [556, 284];

// the simulated upload takes about 4 s, the steps around it about 2 s
const UPDATE_TIMEOUT_MS = 20000;

const FIRMWARE_DIR = path.join(newRunDir({ all: false }), "firmware");

// A file with the vector table of an application: the initial stack pointer
// and the reset handler (system_update.cpp checks them).
function firmwareFile(size, stackPointer, resetHandler) {
    const data = Buffer.alloc(size, 0x5a);
    data.writeUInt32LE(stackPointer, 0);
    data.writeUInt32LE(resetHandler, 4);
    return data;
}

function writeUpdates(stateDir) {
    const updates = path.join(stateDir, "storage", "Updates");
    fs.mkdirSync(updates, { recursive: true });
    fs.writeFileSync(path.join(updates, "module-test.bin"), firmwareFile(4096, 0x20010000, 0x08000201));
    fs.writeFileSync(path.join(updates, "sysmcu-test.bin"), firmwareFile(2048, 0x20009000, 0x080008c1));
    // not a firmware file, the file browser doesn't show it
    fs.writeFileSync(path.join(updates, "readme.txt"), "not a firmware file");
}

const options = { slots: { 1: "dcp405plus" }, simOnly: true, beforeStart: writeUpdates };

async function startUpdate(bb3, target, file) {
    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await touch(bb3, SETTINGS_SYSTEM_INFO);
    await touch(bb3, SYSTEM_INFO_SYSTEM_UPDATE);
    await touch(bb3, target);
    await touch(bb3, file);
    await touch(bb3, FILE_BROWSER_SELECT);
    await touch(bb3, DIALOG_YES);
}

async function voltage(bb3) {
    await bb3.write("INST:SEL CH1");
    return bb3.queryFloat("VOLT?");
}

// Waits until CH1 answers with the voltage, the module is resynced then.
async function waitForVoltage(bb3, expected) {
    const deadline = Date.now() + UPDATE_TIMEOUT_MS;
    let last;
    while (Date.now() < deadline) {
        try {
            last = await voltage(bb3);
            if (Math.abs(last - expected) < 1e-6) {
                return;
            }
        } catch (err) {
            last = err.message;
            await bb3.errors();
        }
        await sleep(250);
    }
    assert.fail(`CH1 voltage ${expected} expected, last answer: ${last}`);
}

test("module update: the modules are reset and resynced", options, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 3.3");

    await startUpdate(bb3, UPDATE_SLOT_1, FILE_MODULE);

    // *RST before the upload, nothing recalls the old state (no auto recall)
    await waitForVoltage(bb3, 0);
    // the update is finished and the module still answers
    await sleep(8000);
    await bb3.write("VOLT 1.5");
    assertNear(await voltage(bb3), 1.5);
    assert.equal(await bb3.queryInt("OUTP?"), 0);
    assert.deepEqual(await bb3.errors(), []);
});

test("module update: profile 0 is recalled when it is the auto recall profile", options, async bb3 => {
    // profile 0 is the auto recall profile by default
    await bb3.write("MEM:STAT:REC:AUTO ON");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 3.3");

    await startUpdate(bb3, UPDATE_SLOT_1, FILE_MODULE);

    // saved before the reset, recalled at the end: first the reset (0) or
    // the stopped module (an error), then 3.3 again
    const deadline = Date.now() + UPDATE_TIMEOUT_MS;
    while ((await voltage(bb3).catch(() => null)) === 3.3) {
        assert.ok(Date.now() < deadline, "the update didn't start");
        await sleep(100);
    }
    await bb3.errors();
    await waitForVoltage(bb3, 3.3);
    assert.deepEqual(await bb3.errors(), []);
});

test("SYSMCU update: the modules stay stopped until the shutdown", options, async bb3 => {
    await startUpdate(bb3, UPDATE_SYSMCU, FILE_SYSMCU);
    await sleep(6000);

    await assert.rejects(voltage(bb3));
    await bb3.errors();
});

test("SYSMCU update with a module firmware file: nothing is stopped", options, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 3.3");

    // the file is checked before the modules are reset
    await startUpdate(bb3, UPDATE_SYSMCU, FILE_MODULE);
    await sleep(2000);

    assertNear(await voltage(bb3), 3.3);
    assert.deepEqual(await bb3.errors(), []);
});

// the only file in the Updates folder
const withUpdate = info => ({
    ...options,
    beforeStart: stateDir => {
        const updates = path.join(stateDir, "storage", "Updates");
        fs.mkdirSync(updates, { recursive: true });
        fs.writeFileSync(path.join(updates, "other.bin"), moduleFile(info));
    }
});
const otherModuleOptions = withUpdate(MIO168PLUS);

for (const [name, otherOptions] of [["module", otherModuleOptions], ["hardware revision", withUpdate(DCP405PLUS_H523)]]) test(`module update with the firmware of another ${name}: refused`, otherOptions, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 3.3");

    await startUpdate(bb3, UPDATE_SLOT_1, FILE_MODULE);
    await sleep(2000);

    assert.match(await bb3.query("SYST:UPD:STAT?"), /^IDLE/);
    assertNear(await voltage(bb3), 3.3);
    assert.deepEqual(await bb3.errors(), []);
});

test("module update with the firmware of another module: allowed in the developer mode", otherModuleOptions, async bb3 => {
    await bb3.write("SYST:DEV ON");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 3.3");

    await startUpdate(bb3, UPDATE_SLOT_1, FILE_MODULE);

    await waitForVoltage(bb3, 0);
});

// the first item of the choice: the firmware files of BB3+ and a storage file
const CHOICE_FIRST = [675, 380];

test("module update with a firmware file of BB3+", {
    ...options,
    env: { EEZ_BB3_FIRMWARE_PATH: FIRMWARE_DIR },
    beforeStart: () => {
        fs.mkdirSync(FIRMWARE_DIR, { recursive: true });
        fs.writeFileSync(path.join(FIRMWARE_DIR, "dcp.bin"), moduleFile({ ...DCP405PLUS, version: 0x0002 }));
    }
}, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 3.3");

    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await touch(bb3, SETTINGS_SYSTEM_INFO);
    await touch(bb3, SYSTEM_INFO_SYSTEM_UPDATE);
    await touch(bb3, UPDATE_SLOT_1);
    await touch(bb3, CHOICE_FIRST);
    await touch(bb3, DIALOG_YES);

    await waitForVoltage(bb3, 0);
    await sleep(8000);
    assert.match(await bb3.query("SYST:UPD:STAT?"), /^SUCC/);
});

test("a module without firmware: the choice has the images for both boards of the DCP405+", {
    slots: { 1: "dcp405plus", 2: 4321 }, simOnly: true,
    env: { EEZ_BB3_FIRMWARE_PATH: FIRMWARE_DIR },
    beforeStart: () => {
        fs.rmSync(FIRMWARE_DIR, { recursive: true, force: true });
        fs.mkdirSync(FIRMWARE_DIR, { recursive: true });
        fs.writeFileSync(path.join(FIRMWARE_DIR, "dcp405plus.bin"), moduleFile({ ...DCP405PLUS, mcu: 0x474 }));
        fs.writeFileSync(path.join(FIRMWARE_DIR, "dcp405plus-h523.bin"), moduleFile(DCP405PLUS_H523));
        fs.writeFileSync(path.join(FIRMWARE_DIR, "mio168plus.bin"), moduleFile(MIO168PLUS));
    }
}, async bb3 => {
    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await touch(bb3, SETTINGS_SYSTEM_INFO);
    await touch(bb3, SYSTEM_INFO_SYSTEM_UPDATE);
    await picture(bb3, "system_update");
    await touch(bb3, UPDATE_SLOT_2);
    assert.equal(await activePage(bb3), INTERNAL_PAGE.SELECT_FROM_ENUM);
    await picture(bb3, "system_update_choice");
});
