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

// The diagnostics of the DCP405+ (module-dcp405plus diag.c) and the page Diagnostics, with
// the hardware faults of its simulator (the settings DCP405PLUS_... in
// src/simulator/hw_sim.c of the module).

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { ModuleDiag, logEvents, readEvents, waitForEvent } from "../lib/diag.mjs";
import { activePage, drag, openSlotSettings, touch, waitForPage } from "../lib/gui.mjs";
import { picture } from "../lib/slot_tiles.mjs";

const slots = { 1: "dcp405plus" };

// display coordinates: the tile Diagnostics of the slot settings, the button of the page
// scrolled to its end
const DIAGNOSTICS = [690, 356];
const CHECK = [400, 200];

function testDiag(name, env, fn) {
    test(`dcp405plus diagnostics: ${name}`, { slots, simOnly: true, env, beforeStart: logEvents }, bb3 => fn(bb3, new ModuleDiag(bb3, 1, "dcp405plus")));
}

// the boards before r4B5 don't detect an open output fuse
const WORKS = { notChecked: ["FUSE"] };

testDiag("everything works", {}, async (bb3, diag) => {
    await diag.waitForState(WORKS);
    assert.equal(await diag.get("fuse"), 3);
    assert.equal(await diag.get("clock"), 0);
    assert.equal(await diag.get("power"), 0);
    assert.equal(await diag.get("eeprom"), 0);
    assertNear(await diag.get("vdda"), 3.3, { abs: 0.01 });
    assert.ok((await diag.get("adc_rate")) >= 1000);
    assert.equal(await diag.get("adc_errors"), 0);
    // no event in two more periods
    await sleep(2500);
    assert.deepEqual(readEvents(bb3).filter(event => /work|sensor|MCU|crash|fuse|clock/.test(event.msg)), []);
});

testDiag("no power on the isolated side", {}, async (bb3, diag) => {
    await diag.waitForState(WORKS);
    await bb3.write("SIMU:PWRG OFF");
    await bb3.waitForError(-260); // Fault detected
    await diag.waitForState({ errors: ["POWER"], notChecked: ["ADC", "FUSE"] });
    assert.equal(await diag.get("power"), 1);
    await bb3.write("SIMU:PWRG ON");
    await diag.waitForState(WORKS);
});

testDiag("no answer from the I/O expander", { DCP405PLUS_IOEXP_FAULT: "1" }, async (bb3, diag) => {
    // PWRGOOD is not known without it
    await diag.waitForState({ errors: ["IOEXP"], notChecked: ["POWER", "ADC", "FUSE"] });
    assert.equal(await diag.get("power"), 3);
    const event = await waitForEvent(bb3, "I/O expander doesn't work");
    assert.equal(event.sev, "error");
});

testDiag("neither chip of the isolated side answers", { DCP405PLUS_IOEXP_FAULT: "1", DCP405PLUS_SENSOR_FAULT: "1" }, async (bb3, diag) => {
    await diag.waitForState({ errors: ["POWER"], notChecked: ["IOEXP", "ADC", "SENSOR", "FUSE"] });
    assert.equal(await diag.get("power"), 2);
});

testDiag("the I/O expander lost its configuration", { DCP405PLUS_IOEXP_FAULT: "2" }, async (bb3, diag) => {
    await diag.waitForState({ errors: ["IOEXP"], notChecked: ["POWER", "ADC", "FUSE"] });
    assert.equal(await diag.get("ioexp_conf"), 0xffffff);
});

testDiag("no temperature sensor and no answer from the ADC", { DCP405PLUS_SENSOR_FAULT: "1", DCP405PLUS_ADC_FAULT: "1" }, async (bb3, diag) => {
    await diag.waitForState({ errors: ["ADC"], warnings: ["SENSOR"], ...WORKS });
    assert.equal(await diag.get("adc_rate"), 0);
    // the events are 10 s apart
    assert.equal((await waitForEvent(bb3, "ADC doesn't work")).sev, "error");
    assert.equal((await waitForEvent(bb3, "No temperature sensor", 20000)).sev, "warning");
});

testDiag("the ADC is started again all the time, a low supply", { DCP405PLUS_ADC_FAULT: "2", DCP405PLUS_VDDA: "2.9" }, async (bb3, diag) => {
    await diag.waitForState({ errors: ["ADC", "MCU"], ...WORKS });
    assert.ok((await diag.get("adc_errors")) > 0);
});

testDiag("no answer from the EEPROM, a crash", { DCP405PLUS_EEPROM_FAULT: "1", DCP405PLUS_CRASH: "1" }, async (bb3, diag) => {
    await diag.waitForState({ errors: ["EEPROM"], warnings: ["RESET"], ...WORKS });
    assert.equal(await diag.get("eeprom"), 1);
    // DEBUg:MODule:FIELd? answers with a float
    assertNear(await diag.get("fault_pc"), 0x08001234, { abs: 16 });
    await waitForEvent(bb3, "EEPROM doesn't work");
    assert.equal((await waitForEvent(bb3, "Restarted after a crash", 20000)).sev, "warning");
});

testDiag("the output fuse", { DCP405PLUS_FUSE: "1", DCP405PLUS_CLOCK: "1" }, async (bb3, diag) => {
    // only while the output is on and has more than 4.5 V
    await diag.waitForState(WORKS);
    assert.equal(await diag.get("fuse"), 2);
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 3");
    await bb3.write("CURR 1");
    await bb3.write("OUTP ON");
    await sleep(2500);
    await diag.waitForState(WORKS);
    await bb3.write("VOLT 10");
    await diag.waitForState({});
    assert.equal(await diag.get("fuse"), 0);
    await bb3.write("OUTP OFF");
    await diag.waitForState(WORKS);
    assert.deepEqual(await bb3.errors(), []);
});

testDiag("an open output fuse, no clock from BB3+", { DCP405PLUS_FUSE: "2", DCP405PLUS_CLOCK: "2" }, async (bb3, diag) => {
    await diag.waitForState({ warnings: ["CLOCK"], ...WORKS });
    assert.equal((await waitForEvent(bb3, "No 10 MHz clock from BB3+")).sev, "warning");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 10");
    await bb3.write("CURR 1");
    await bb3.write("OUTP ON");
    await diag.waitForState({ errors: ["FUSE"], warnings: ["CLOCK"] });
    assert.equal(await diag.get("fuse"), 1);
    // the events are 10 s apart
    assert.equal((await waitForEvent(bb3, "Output fuse is open", 20000)).sev, "error");
});

testDiag("the page, a check of the EEPROM that doesn't write", { DCP405PLUS_EEPROM_FAULT: "2" }, async (bb3, diag) => {
    const settings = await openSlotSettings(bb3, 1);
    await picture(bb3, "dcp405plus_slot_settings");
    await touch(bb3, DIAGNOSTICS);
    await waitForPage(bb3, page => page < 0 && page !== settings, "the page Diagnostics");
    await diag.waitForState(WORKS);
    await picture(bb3, "dcp405plus_diagnostics");
    await drag(bb3, [300, 380], [300, 60]);
    await drag(bb3, [300, 380], [300, 60]);
    await picture(bb3, "dcp405plus_diagnostics_end");

    // not while the output is on
    await bb3.write("OUTP ON");
    await sleep(200);
    await touch(bb3, CHECK);
    assert.equal(await diag.get("eeprom"), 0);
    await bb3.write("OUTP OFF");
    await sleep(200);
    await touch(bb3, CHECK);
    await diag.waitFor("eeprom", 2);
    await diag.waitForState({ errors: ["EEPROM"], ...WORKS });
    await picture(bb3, "dcp405plus_diagnostics_eeprom");
    assert.ok((await activePage(bb3)) < 0);
    assert.deepEqual(await bb3.errors(), []);
});
