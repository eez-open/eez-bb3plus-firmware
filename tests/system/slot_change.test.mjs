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

// A module is taken out of a slot of the simulator and another one is put in it
// while BB3+ runs (modules::changeSlotModule, SIMUlator:SLOT:MODule, the module
// dropdowns of the front panel), and the LEDs on the front masks.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import {
    PAGE,
    USER_SWITCH_3,
    activePage,
    openSlotSettings,
    touchWindow,
    waitForGui,
    waitForPage,
} from "../lib/gui.mjs";
import { moduleType } from "../lib/simulator.mjs";

async function setModule(bb3, slot, name) {
    await bb3.write(`SIMU:SLOT:MOD ${slot},${moduleType(name)}`);
    assert.equal(await bb3.queryInt(`SIMU:SLOT:MOD? ${slot}`), moduleType(name));
    if (name === undefined) {
        assert.equal(await bb3.queryStr(`SYST:SLOT:MOD? ${slot}`), "");
        return;
    }
    for (const end = Date.now() + 20000; (await bb3.queryStr(`SYST:SLOT:MOD? ${slot}`)) === ""; ) {
        assert.ok(Date.now() < end, `slot ${slot}: ${name} doesn't start`);
        await sleep(50);
    }
}

// a power channel of a new module is ready after the module test
async function select(bb3, channel) {
    for (const end = Date.now() + 20000; ; ) {
        try {
            await bb3.write(`INST:SEL CH${channel}`);
            return;
        } catch (err) {
            if (err.code !== -240 || Date.now() > end) {
                throw err;
            }
            await bb3.errors();
        }
        await sleep(50);
    }
}

async function waitForLeds(bb3, slot, expected) {
    for (const end = Date.now() + 5000; ; ) {
        const leds = await bb3.query(`SIMU:SLOT:LED? ${slot}`);
        if (leds === expected) {
            return;
        }
        assert.ok(Date.now() < end, `slot ${slot}: the LEDs are ${leds}, not ${expected}`);
        await sleep(50);
    }
}

test("slot change: channels are numbered by the slots, the others keep their settings", { slots: { 2: "dcp405plus", 5: "mio168plus" }, simOnly: true }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 7");
    await bb3.write("CURR 1.5");
    await bb3.write("OUTP ON");

    // a channel before it: CH1 becomes CH2
    await setModule(bb3, 1, "dcp405plus");
    assert.equal(await bb3.queryInt("SYST:CHAN:COUN?"), 2);
    await select(bb3, 1);
    assertNear(await bb3.queryFloat("VOLT?"), 0);
    assert.equal(await bb3.queryInt("OUTP?"), 0);
    await bb3.write("VOLT 3");
    await select(bb3, 2);
    assertNear(await bb3.queryFloat("VOLT?"), 7);
    assertNear(await bb3.queryFloat("CURR?"), 1.5);
    assert.equal(await bb3.queryInt("OUTP?"), 1);
    await sleep(500);
    assertNear(await bb3.queryFloat("MEAS:VOLT?"), 7, { abs: 0.1 });

    // another type in the slot of the new one
    await setModule(bb3, 1, "demo-psu");
    await setModule(bb3, 4, "mio168plus");
    await setModule(bb3, 1);
    assert.equal(await bb3.queryInt("SYST:CHAN:COUN?"), 1);
    await select(bb3, 1);
    assertNear(await bb3.queryFloat("VOLT?"), 7);
    assert.equal(await bb3.queryInt("OUTP?"), 1);

    // the same type again starts from its power on state
    await setModule(bb3, 2);
    assert.equal(await bb3.queryInt("SYST:CHAN:COUN?"), 0);
    await setModule(bb3, 2, "dcp405plus");
    await select(bb3, 1);
    assertNear(await bb3.queryFloat("VOLT?"), 0);
    assert.equal(await bb3.queryInt("OUTP?"), 0);

    // for the next start
    const types = fs.readFileSync(path.join(bb3.sim.stateDir, "storage", "slot_types.txt"), "utf8");
    assert.match(types, /slot1=0x0000\s+slot2=0x999A\s+slot3=0x0000\s+slot4=0x9999\s+slot5=0x9999/i);
});

test("slot change: many times, with the settings of the module open", { slots: { 1: "dcp405plus", 2: "mio168plus" }, simOnly: true, timeout: 180000 }, async bb3 => {
    await openSlotSettings(bb3, 2);
    await setModule(bb3, 2);
    await waitForPage(bb3, page => page === PAGE.MAIN, "the settings page of the removed module");

    const names = ["dcp405plus", "mio168plus", "demo-psu", "demo-scope", "basic", undefined];
    for (let i = 0; i < 24; i++) {
        const slot = 1 + (i % 5);
        const name = names[(i * 5 + 1) % names.length];
        // a wide module fits in the slots 1, 2 and 4, and covers the slots 3 and 5
        const isCovered = slot === 3 || slot === 5 ? (await bb3.queryInt(`SIMU:SLOT:MOD? ${slot - 1}`)) === moduleType("dcp405plus") : false;
        if (name !== undefined && (isCovered || (name === "dcp405plus" && (slot === 3 || slot === 5)))) {
            await bb3.expectError(`SIMU:SLOT:MOD ${slot},${moduleType(name)}`, -221);
        } else {
            await setModule(bb3, slot, name);
        }
        assert.equal(await activePage(bb3), PAGE.MAIN);
    }
    for (const slot of [1, 2, 4]) {
        await setModule(bb3, slot, "dcp405plus");
    }
    assert.equal(await bb3.queryInt("SYST:CHAN:COUN?"), 3);
    for (let channel = 1; channel <= 3; channel++) {
        await select(bb3, channel);
        await bb3.write(`VOLT ${channel}`);
        await bb3.write("CURR 1");
        await bb3.write("OUTP ON");
    }
    await sleep(1000);
    for (let channel = 1; channel <= 3; channel++) {
        assertNear(await bb3.queryFloat(`MEAS:VOLT? CH${channel}`), channel, { abs: 0.1 });
    }
    // what a removed module used is freed 10 s after it
    await sleep(11000);
    await openSlotSettings(bb3, 1);
    await touchWindow(bb3, USER_SWITCH_3);
    assertNear(await bb3.queryFloat("MEAS:VOLT? CH3"), 3, { abs: 0.1 });
});

test("front panel: LEDs of the modules", { slots: { 1: "dcp405plus", 2: "demo-psu", 3: "mio168plus" }, simOnly: true }, async bb3 => {
    // CC, CV, RPC, RPV, Sense, Output
    await waitForLeds(bb3, 1, "0,0,0,0,0,0");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 5");
    await bb3.write("CURR 1");
    await bb3.write("OUTP ON");
    await waitForLeds(bb3, 1, "0,1,0,0,0,1");
    await bb3.write("SIMU:LOAD 1");
    await waitForLeds(bb3, 1, "1,0,0,0,0,1");
    await bb3.write("VOLT:SENS EXT");
    await waitForLeds(bb3, 1, "1,0,0,0,1,1");
    await bb3.write("OUTP OFF");
    await waitForLeds(bb3, 1, "0,0,0,0,1,0");
    await waitForLeds(bb3, 2, "0");
    assert.equal(await bb3.query("SIMU:SLOT:LED? 3"), "NONE");
    assert.equal(await bb3.query("SIMU:SLOT:LED? 4"), "NONE");
});

test("slot change: a wide module takes out the module in the slot it covers", { slots: { 2: "mio168plus", 3: "demo-psu", 5: "mio168plus" }, simOnly: true }, async bb3 => {
    await setModule(bb3, 2, "dcp405plus");
    assert.equal(await bb3.queryInt("SIMU:SLOT:MOD? 3"), 0);
    assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 3"), "");
    await bb3.expectError(`SIMU:SLOT:MOD 3,${moduleType("demo-psu")}`, -221);
    await bb3.expectError(`SIMU:SLOT:MOD 5,${moduleType("dcp405plus")}`, -221);
    assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 5"), "MIO168+");
    // the slot is free again
    await setModule(bb3, 2, "mio168plus");
    await setModule(bb3, 3, "demo-psu");
    assert.deepEqual(await bb3.errors(), []);
});

// what the harness doesn't wait for: a module in a covered slot and one that is too
// wide for its slot
function storeMisplacedModules(stateDir) {
    const file = path.join(stateDir, "storage", "slot_types.txt");
    const types = fs.readFileSync(file, "utf8");
    fs.writeFileSync(file, types.replace("slot3=0x0000", "slot3=0x9999").replace("slot5=0x0000", "slot5=0x999A"));
}

test("slots at the start: stored modules that don't fit are taken out", { slots: { 2: "dcp405plus", 4: "mio168plus" }, simOnly: true, beforeStart: storeMisplacedModules }, async bb3 => {
    assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 2"), "DCP405+");
    assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 3"), "");
    assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 4"), "MIO168+");
    assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 5"), "");
    const types = fs.readFileSync(path.join(bb3.sim.stateDir, "storage", "slot_types.txt"), "utf8");
    assert.match(types, /slot3=0x0000\s+slot4=0x9999\s+slot5=0x0000/i);
});

test("slot change: a module that is coupled, recorded and in a list", { slots: { 1: "dcp405plus", 2: "dcp405plus", 4: "mio168plus" }, simOnly: true }, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");
    assert.equal(await bb3.queryStr("INST:COUP:TRAC?"), "PAR1_2");
    await setModule(bb3, 2);
    assert.equal(await bb3.queryStr("INST:COUP:TRAC?"), "NONE");
    assert.equal(await bb3.query("SIMU:REL?"), "NONE");
    await setModule(bb3, 2, "dcp405plus");
    await select(bb3, 2);

    // the recorded module is removed while it is recorded
    await bb3.write('SENS:DLOG:ITEM1 "U",(@101)');
    await bb3.write('SENS:DLOG:ITEM2 "AIN1",(@403)');
    await bb3.write("SENS:DLOG:PER 0.02");
    await bb3.write("SENS:DLOG:TIME 2");
    await bb3.write('INIT:DLOG "/Recordings/removed.dlog"');
    await sleep(500);
    await setModule(bb3, 4, "demo-scope");
    await sleep(2500);
    assert.ok(fs.statSync(path.join(bb3.sim.stateDir, "storage", "Recordings", "removed.dlog")).size > 0);
    assert.deepEqual(await bb3.errors(), []);

    // a list
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:MODE LIST");
    await bb3.write("CURR:MODE LIST");
    await bb3.write("LIST:VOLT 1,2,3");
    await bb3.write("LIST:CURR 1");
    await bb3.write("LIST:DWEL 5");
    await bb3.write("TRIG:SOUR IMM");
    await bb3.write("INIT");
    await sleep(300);
    await setModule(bb3, 1);
    await sleep(300);
    await select(bb3, 1);
    await bb3.write("VOLT 4");
    assertNear(await bb3.queryFloat("VOLT?"), 4);
    assert.equal(await bb3.queryInt("SYST:CHAN:COUN?"), 1);
});

test("slot change: the dropdown of the front panel", { slots: { 1: "dcp405plus", 4: "demo-psu" }, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    // slot 4: the dropdown and its item DCP405+ (window coordinates)
    await touchWindow(bb3, [1649, 872]);
    await touchWindow(bb3, [1602, 686]);
    for (const end = Date.now() + 20000; (await bb3.queryStr("SYST:SLOT:MOD? 4")) !== "DCP405+"; ) {
        assert.ok(Date.now() < end, "slot 4 is not changed");
        await sleep(100);
    }
    assert.equal(await bb3.queryInt("SYST:CHAN:COUN?"), 2);
});
