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

// The diagnostics of the BIO2210 (module-bio2210 diag.c, ioexp.c, eeprom.c), with the
// hardware faults of its simulator (the settings BIO2210_... in src/simulator/hw_sim.c of
// the module).

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";

const slots = { 2: "bio2210" };

// the strings of DIAGnostic:MODule? by the name of the part, without the name
async function getDiagnostics(bb3) {
    await bb3.write("INST:SEL (@201)");
    const response = await bb3.query("DIAG:MOD?");
    const items = {};
    for (const [, status, name, text] of response.matchAll(/"(OK|WARNING|ERROR) ([^:"]+): ([^"]*)"/g)) {
        items[name] = `${status} ${text}`;
    }
    assert.equal(Object.keys(items).length, 9, response);
    return items;
}

function testFault(name, env, fn) {
    test(`bio2210 diagnostics: ${name}`, { slots, simOnly: true, env }, fn);
}

testFault("everything works", {}, async bb3 => {
    // the first second is measured
    await sleep(1500);
    const items = await getDiagnostics(bb3);
    for (const [name, text] of Object.entries(items)) {
        assert.match(text, /^OK /, name);
    }
    assert.match(items["I/O expander"], /FXL6408 works, ID 0xA0$/);
    assert.equal(await bb3.query("DIAG:MOD:STAT?"), "0,0");

    // the check needs the switches off
    await bb3.write("ROUT:CLOS (@217)");
    await bb3.expectError("DIAG:MOD:CHEC", -221);
    assert.equal(await bb3.query("ROUT:CLOS? (@217)"), "1");
    await bb3.write("ROUT:OPEN:ALL");
    await bb3.write("SOUR:DIG:VIO 3.3");
    await bb3.write("DIAG:MOD:CHEC");
    assert.equal(await bb3.query("DIAG:MOD:STAT?"), "0,0");
    assert.equal(await bb3.queryFloat("SOUR:DIG:VIO?"), 3.3);
});

testFault("no answer from the I/O expander", { BIO2210_IOEXP_FAULT: "1" }, async bb3 => {
    assert.match((await getDiagnostics(bb3))["I/O expander"], /^ERROR no answer at 0x43, address not acknowledged, failed transfers \d+/);
    assert.equal(await bb3.query("DIAG:MOD:STAT?"), "1,0");
    // the rest of the module works
    await bb3.expectError("ROUT:CLOS (@217)", -240);
    assert.equal(await bb3.query("ROUT:CLOS? (@217)"), "0");
    await bb3.expectError("SOUR:DIG:VIO 3.3", -240);
    await bb3.write("INST:SEL (@202)");
    await bb3.write("SOUR:DIG:DATA 5");
    assert.equal(await bb3.queryInt("MEAS:DIG? (@201)"), 5);
});

testFault("another device instead of the I/O expander", { BIO2210_IOEXP_FAULT: "2" }, async bb3 => {
    assert.match((await getDiagnostics(bb3))["I/O expander"], /^ERROR not a FXL6408, ID 0x40/);
    await bb3.expectError("ROUT:CLOS (@217)", -240);
});

testFault("a bit of a register of the I/O expander doesn't change", { BIO2210_IOEXP_FAULT: "3" }, async bb3 => {
    assert.match((await getDiagnostics(bb3))["I/O expander"], /^ERROR register 0x05 is 0x51, written 0x55/);
});

testFault("pins of the I/O expander without a connection", { BIO2210_IOEXP_OPEN_PINS: "34" }, async bb3 => {
    assert.match((await getDiagnostics(bb3))["I/O expander"], /^ERROR no connection to the driver of SW2 SW6$/);
    // the others work
    await bb3.write("ROUT:CLOS (@217)");
    assert.equal(await bb3.query("ROUT:CLOS? (@217)"), "1");
});

testFault("the I/O expander answers later", { BIO2210_IOEXP_LATE_MS: "6000" }, async bb3 => {
    for (let i = 0; ; i++) {
        const text = (await getDiagnostics(bb3))["I/O expander"];
        if (text.startsWith("OK ")) {
            break;
        }
        assert.match(text, /^ERROR no answer/);
        assert.ok(i < 40);
        await sleep(300);
    }
    await bb3.write("ROUT:CLOS (@217)");
    assert.equal(await bb3.query("ROUT:CLOS? (@217)"), "1");
});

testFault("no answer from the EEPROM", { BIO2210_EEPROM_FAULT: "1" }, async bb3 => {
    assert.match((await getDiagnostics(bb3)).EEPROM, /^ERROR no answer at 0x50, address not acknowledged/);
});

testFault("the EEPROM doesn't write", { BIO2210_EEPROM_FAULT: "2" }, async bb3 => {
    assert.match((await getDiagnostics(bb3)).EEPROM, /^OK /);
    await bb3.write("DIAG:MOD:CHEC");
    assert.match((await getDiagnostics(bb3)).EEPROM, /^ERROR a written page reads back different/);
});

testFault("SDA held low", { BIO2210_SDA_LOW: "1" }, async bb3 => {
    const items = await getDiagnostics(bb3);
    assert.equal(items["I2C lines"], "ERROR low SDA");
    assert.match(items["I/O expander"], /^ERROR no answer at 0x43, SCL or SDA held low/);
    assert.match(items.EEPROM, /^ERROR no answer at 0x50, SCL or SDA held low/);
});

testFault("no 10 MHz clock, an over-voltage on a pin, a crash", { BIO2210_NO_CLOCK: "1", BIO2210_CLAMP: "1", BIO2210_CRASH: "1" }, async bb3 => {
    const items = await getDiagnostics(bb3);
    assert.equal(items.Clock, "ERROR no 10 MHz of BB3+, internal oscillator");
    assert.equal(items["Pin voltage"], "ERROR is above +VIO, the digital inputs are blocked, high then: DIN1, CLAMP_FAULT is an input, now low");
    assert.equal(items["Last reset"], "WARNING crash, PC 08001234, LR 08005678, CFSR 00008200");
    assert.equal(await bb3.query("DIAG:MOD:STAT?"), "2,1");
    // the clock output needs the clock
    await bb3.expectError("SOUR:DIG:CLOC ON", -240);
});
