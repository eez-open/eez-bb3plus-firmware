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

// The SYSTem commands of BB3+ and the channel errors: the result formats,
// the refused settings, the removed commands.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { Scpi, test } from "../lib/bb3test.mjs";
import { freePorts } from "../lib/simulator.mjs";

const dcp = { 1: "dcp405plus" };
const mio = { 1: "mio168plus" };

// the error text of a command that fails with the code
async function errorText(bb3, command, code) {
    const err = await bb3.expectError(command, code);
    return err.errors[0][1];
}

test("a channel error has the channel after a semicolon", {
    slots: { 1: "dcp405plus", 2: "dcp405plus" },
    simOnly: true,
    // the power stage of slot 1 outputs 10 V more than set
    env: { DCP405PLUS_U_OFFSET: "10" },
}, async bb3 => {
    // the outputs of both modules in parallel (the relays only, no coupling):
    // slot 2 measures the voltage of slot 1 while its output is off
    await bb3.write("SIMU:REL PAR");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 35");
    await bb3.write("CURR 1");
    // 45 V on the outputs, more than the 40 V the DCP405+ allows
    await bb3.write("SIMU:LOAD 10000");
    await bb3.write("OUTP ON");
    await sleep(1000);
    try {
        // one code for every channel, the channel is the device-dependent
        // information
        assert.equal(await errorText(bb3, "OUTP ON,(@201)", 510), "External voltage detected;(@201)");
    } finally {
        await bb3.write("OUTP OFF,(@101)");
        await bb3.write("SIMU:REL NONE");
    }
});

test("the other errors have no information, -113 the header", { slots: dcp }, async bb3 => {
    assert.equal(await errorText(bb3, "VOLT 1000", -222), "Data out of range");
    // the "**ERROR" line has the description only, SYSTem:ERRor? the header too
    await assert.rejects(bb3.write("XYZ:ABC"));
    assert.deepEqual(await bb3.errors(), [[-113, "Undefined header;XYZ:ABC"]]);
});

test("choice queries return the short form without quotes", { slots: dcp }, async bb3 => {
    assert.equal(await bb3.query("TRIG:SOUR?"), "IMM");
    assert.equal(await bb3.query("SYST:COMM:RLST?"), "LOC");
    assert.equal(await bb3.query("SYST:DIG:PIN1:FUNC?"), "NONE");
    assert.equal(await bb3.query("SYST:DIG:PIN1:POL?"), "POS");
    assert.equal(await bb3.query("SYST:FORM:DATE?"), "DMY");
});

test("I/O pins: POSitive after *RST, NONE accepted, PWM refused", { slots: dcp }, async bb3 => {
    await bb3.write("SYST:DIG:PIN1:POL NEG");
    await bb3.write("*RST");
    for (let pin = 1; pin <= 6; pin++) {
        assert.equal(await bb3.query(`SYST:DIG:PIN${pin}:POL?`), "POS");
    }
    await bb3.write("SYST:DIG:PIN2:FUNC NONE");
    assert.equal(await bb3.query("SYST:DIG:PIN2:FUNC?"), "NONE");
    // no PWM driver yet (PWM is on pin 5, DOUT2)
    await bb3.expectError("SYST:DIG:PIN5:FUNC PWM", -241);
    assert.equal(await bb3.query("SYST:DIG:PIN5:FUNC?"), "NONE");
});

test("the time zone and the DST come from the OS, they can't be set", { slots: dcp }, async bb3 => {
    assert.match(await bb3.query("SYST:TIME:ZONE?"), /^"[+-]\d\d:\d\d"$/);
    assert.match(await bb3.query("SYST:TIME:DST?"), /^[01]$/);
    await bb3.expectError('SYST:TIME:ZONE "+01:00"', -113);
    await bb3.expectError("SYST:TIME:DST EU", -113);
});

test("removed: NTP, LFRequency; ENABle without NTP and SOCKets", { slots: dcp }, async bb3 => {
    await bb3.expectError("SYST:COMM:NTP?", -113);
    await bb3.expectError("SYST:COMM:NTP:FREQ?", -113);
    await bb3.expectError("SYST:LFR?", -113);
    await bb3.expectError("SYST:LFR 60", -113);
    await bb3.expectError("SYST:COMM:ENAB? NTP", -224);
    await bb3.expectError("SYST:COMM:ENAB? SOCK", -224);
    assert.equal(await bb3.query("SYST:COMM:ENAB? ETH"), "1");
});

test("network settings: the OS values, the host name is refused", { slots: dcp }, async bb3 => {
    assert.match(await bb3.query("SYST:COMM:ETH:DHCP?"), /^[01]$/);
    for (const query of ["ADDR", "DNS", "GATE", "SMAS"]) {
        assert.match(await bb3.query(`SYST:COMM:ETH:${query}?`), /^"\d+\.\d+\.\d+\.\d+"$/, query);
    }
    assert.match(await bb3.query("SYST:COMM:ETH:HOST?"), /^".+"$/);
    await bb3.expectError('SYST:COMM:ETH:HOST "abc"', 772);
});

test("fan and CPU revision", { slots: dcp }, async bb3 => {
    await bb3.expectError("SYST:FAN:SPE?", -241);
    await bb3.expectError("SYST:FAN:STAT?", -241);
    assert.equal(await bb3.queryStr("SYST:CPU:VERS?"), "N/A");
});

test("CHANnel:OPTion? has a result", { slots: dcp }, async bb3 => {
    const options = await bb3.query("SYST:CHAN:OPT? (@101)");
    assert.match(options, /"Volt"/);
});

test("the temperature commands: AUX is missing, a channel without a sensor too", { slots: mio }, async bb3 => {
    await bb3.expectError("SYST:MEAS:TEMP? AUX", -241);
    await bb3.expectError("SYST:MEAS:TEMP?", -241);
    await bb3.expectError("SYST:TEMP:PROT? AUX", -241);
    // the MIO168+ has no temperature sensor
    await bb3.expectError("SYST:TEMP:PROT? (@101)", -241);
    await bb3.expectError("SYST:MEAS:TEMP? (@101)", -241);
});

test("AUX goes to BB3+ also when a module has the temperature commands", { slots: dcp }, async bb3 => {
    await bb3.expectError("SYST:TEMP:PROT? AUX", -241);
    await bb3.expectError("SYST:MEAS:TEMP? AUX", -241);
});

test("a pin label: the missing pin first", { slots: mio }, async bb3 => {
    // DIN of the MIO168+ has 8 pins
    await bb3.expectError('SYST:CHAN:PIN:LAB (@101),9,"x"', -241);
    await bb3.expectError('SYST:CHAN:PIN:LAB (@101),9,""', -241);
    await bb3.expectError('SYST:CHAN:PIN:LAB (@101),1,"too long label"', -222);
});

test("front panel lock: KLOCk OFF clears it, a client that is gone ends RWLock", { slots: dcp, simOnly: true }, async bb3 => {
    await bb3.write("SYST:KLOC");
    assert.equal(await bb3.query("SYST:COMM:RLST?"), "REM");
    await bb3.write("SYST:KLOC OFF");
    assert.equal(await bb3.query("SYST:COMM:RLST?"), "LOC");

    await bb3.write("SYST:RWL");
    assert.equal(await bb3.query("SYST:COMM:RLST?"), "RWL");
    bb3.close();
    // one client at a time: the next one is accepted when this one is gone
    const second = await Scpi.connect("127.0.0.1", bb3.sim.scpiPort);
    try {
        assert.equal(await second.query("SYST:COMM:RLST?"), "LOC");
    } finally {
        second._send("SIMU:EXIT\n");
        second.close();
    }
});

test("the SCPI port: range, the push and debugger ports refused", { slots: dcp, simOnly: true }, async bb3 => {
    await bb3.expectError("SYST:COMM:ETH:PORT 0", -222);
    await bb3.expectError("SYST:COMM:ETH:PORT 65536", -222);
    await bb3.expectError(`SYST:COMM:ETH:PORT ${bb3.sim.pushPort}`, -221);
    await bb3.expectError(`SYST:COMM:ETH:PORT ${bb3.sim.debuggerPort}`, -221);
});

test("the SCPI port changes at once", { slots: dcp, simOnly: true }, async bb3 => {
    const [port] = await freePorts(1);
    // the server closes this connection and listens on the new port
    bb3._send(`SYST:COMM:ETH:PORT ${port}\n`);
    let second = null;
    for (let i = 0; i < 50 && !second; i++) {
        await sleep(100);
        try {
            second = await Scpi.connect("127.0.0.1", port, 1000);
        } catch {
            // not yet
        }
    }
    assert.ok(second, `no server on port ${port}`);
    bb3.close();
    try {
        assert.equal(await second.queryInt("SYST:COMM:ETH:PORT?"), port);
    } finally {
        second._send("SIMU:EXIT\n");
        second.close();
    }
});
