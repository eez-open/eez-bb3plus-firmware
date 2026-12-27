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

// The diagnostics of the MIO168+ (module-mio168plus diag.c) and the page Diagnostics, with
// the hardware faults of its simulator (the settings MIO168PLUS_... in
// src/simulator/hw_sim.c of the module).

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { ModuleDiag, logEvents, readEvents, waitForEvent } from "../lib/diag.mjs";
import { activePage, drag, openSlotSettings, touch, waitForPage } from "../lib/gui.mjs";
import { picture } from "../lib/slot_tiles.mjs";

const slots = { 1: "mio168plus" };

// display coordinates: the tile Diagnostics of the slot settings, the button of the page
// scrolled to its end
const DIAGNOSTICS = [600, 297];
const CHECK = [400, 200];

function testDiag(name, env, fn) {
    test(`mio168plus diagnostics: ${name}`, { slots, simOnly: true, env, beforeStart: logEvents }, bb3 => fn(bb3, new ModuleDiag(bb3, 1, "mio168plus")));
}

testDiag("everything works", {}, async (bb3, diag) => {
    await diag.waitForState({});
    assert.equal(await diag.get("din_conf"), 0xff38);
    assert.equal(await diag.get("afe_conf"), 0xc03f);
    assert.equal(await diag.get("eeprom"), 0);
    assertNear(await diag.get("vdda"), 3.3, { abs: 0.01 });
    const rate = await diag.get("adc_rate");
    assert.ok(rate > 15000 && rate < 17000, `${rate}`);
    // no event in two more periods
    await sleep(2500);
    assert.deepEqual(readEvents(bb3).filter(event => /work|answer|MCU|crash/.test(event.msg)), []);
});

testDiag("no AFE board", { MIO168PLUS_NO_AFE: "1" }, async (bb3, diag) => {
    // not an error, without an event
    await diag.waitForState({ notChecked: ["AFE", "AMPLIFIERS", "ADC"] });
    await sleep(2500);
    assert.deepEqual(readEvents(bb3).filter(event => /AFE|ADC/.test(event.msg)), []);
});

testDiag("DIN and DOUT don't work", { MIO168PLUS_DIN_FAULT: "2", MIO168PLUS_DOUT_FAULT: "1" }, async (bb3, diag) => {
    // the alarm of the DACs is an input of the I/O expander
    await diag.waitForState({ errors: ["DIN", "DOUT"], notChecked: ["AOUT"] });
    assert.equal(await diag.get("din_conf"), 0xff3f);
    assert.equal((await waitForEvent(bb3, "DIN I/O expander doesn't work")).sev, "error");
    await waitForEvent(bb3, "DOUT switch doesn't answer");
});

testDiag("the alarm of a DAC, the faults of the isolated amplifiers", { MIO168PLUS_DAC_ALARM: "1", MIO168PLUS_AMPLIFIER_FAULT: "2" }, async (bb3, diag) => {
    await diag.waitForState({ warnings: ["AOUT", "AMPLIFIERS"] });
    assert.equal(await diag.get("amplifier_faults"), 2);
    assert.equal(await bb3.query("DIAG:INFO:AOUT:ALAR?"), "1");
    assert.equal(await bb3.query("DIAG:INFO:AFE?"), "1,0,1");
});

testDiag("the AFE3+ doesn't answer", { MIO168PLUS_AFE_FAULT: "3", MIO168PLUS_ADC_FAULT: "1" }, async (bb3, diag) => {
    await diag.waitForState({ errors: ["AFE", "ADC"], notChecked: ["AMPLIFIERS"] });
    assert.equal(await diag.get("afe"), 3);
    assert.equal(await diag.get("adc_rate"), 0);
    await waitForEvent(bb3, "AFE doesn't work");
    await waitForEvent(bb3, "ADC doesn't work");
});

testDiag("the ADC is started again all the time, a high supply, a crash", { MIO168PLUS_ADC_FAULT: "2", MIO168PLUS_VDDA: "3.6", MIO168PLUS_CRASH: "1" }, async (bb3, diag) => {
    await diag.waitForState({ errors: ["ADC", "MCU"], warnings: ["RESET"] });
    assert.ok((await diag.get("adc_restarts")) > 0);
    // DEBUg:MODule:FIELd? answers with a float
    assertNear(await diag.get("fault_pc"), 0x08001234, { abs: 16 });
    await waitForEvent(bb3, "MCU supply out of range");
    assert.equal((await waitForEvent(bb3, "Restarted after a crash")).sev, "warning");
});

testDiag("no answer from the EEPROM", { MIO168PLUS_EEPROM_FAULT: "1" }, async (bb3, diag) => {
    await diag.waitForState({ errors: ["EEPROM"] });
    assert.equal(await diag.get("eeprom"), 1);
    await waitForEvent(bb3, "EEPROM doesn't work");
});

testDiag("the page, a check of the EEPROM that doesn't write", { MIO168PLUS_EEPROM_FAULT: "2" }, async (bb3, diag) => {
    const settings = await openSlotSettings(bb3, 1);
    await picture(bb3, "mio168plus_slot_settings");
    await touch(bb3, DIAGNOSTICS);
    await waitForPage(bb3, page => page < 0 && page !== settings, "the page Diagnostics");
    await diag.waitForState({});
    await picture(bb3, "mio168plus_diagnostics");
    await drag(bb3, [300, 380], [300, 60]);
    await drag(bb3, [300, 380], [300, 60]);
    await picture(bb3, "mio168plus_diagnostics_end");
    await touch(bb3, CHECK);
    await diag.waitFor("eeprom", 2);
    await diag.waitForState({ errors: ["EEPROM"] });
    await picture(bb3, "mio168plus_diagnostics_eeprom");
    assert.ok((await activePage(bb3)) < 0);
    assert.deepEqual(await bb3.errors(), []);
});
