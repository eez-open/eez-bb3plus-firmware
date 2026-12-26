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

// The loads on the terminals of the slots (src/bb3/platform/simulator/load.cpp):
// SIMUlator:SLOT:LOAD, and what a DCP405+ measures with them. The models have
// their own unit tests (tests/unit/load_test.cpp).

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { touchWindow, waitForGui } from "../lib/gui.mjs";

const pairOptions = { slots: { 1: "dcp405plus", 2: "dcp405plus" }, simOnly: true };
const options = { slots: { 1: "dcp405plus", 5: "mio168plus" }, simOnly: true };

const TYPES = ["RES", "ELO", "WAV", "IOT", "CAP", "CONV", "LED", "LAMP", "MOT", "BATT", "FAUL", "SOL", "HEAT"];

async function setLoad(bb3, slot, type, params = {}) {
    await bb3.write(`SIMU:SLOT:LOAD ${slot},${type}`);
    for (const [name, value] of Object.entries(params)) {
        await bb3.write(`SIMU:SLOT:LOAD:PAR ${slot},${name},${value}`);
    }
}

async function setOutput(bb3, voltage, current) {
    await bb3.write("INST:SEL CH1");
    await bb3.write(`VOLT ${voltage}`);
    await bb3.write(`CURR ${current}`);
    await bb3.write("OUTP ON");
}

const measureLoad = async (bb3, slot) => (await bb3.query(`SIMU:SLOT:LOAD:MEAS? ${slot}`)).split(",").map(x => (isNaN(x) ? x : parseFloat(x)));

// Waits until condition(measureLoad) is true.
async function waitForLoad(bb3, slot, condition, what, timeoutMs = 10000) {
    for (const end = Date.now() + timeoutMs; ; ) {
        const values = await measureLoad(bb3, slot);
        if (condition(values)) {
            return values;
        }
        assert.ok(Date.now() < end, `${what}: ${values}`);
        await sleep(20);
    }
}

test("loads: a resistor of 10 ohm at the start", options, async bb3 => {
    for (const slot of [1, 2, 5]) {
        assert.equal(await bb3.query(`SIMU:SLOT:LOAD? ${slot}`), "RES");
        assert.equal(await bb3.queryFloat(`SIMU:SLOT:LOAD:PAR? ${slot},RES`), 10);
        assert.equal(await bb3.query(`SIMU:SLOT:LOAD:STAT? ${slot}`), "1");
    }
    await setOutput(bb3, 5, 1);
    await sleep(100);
    assertNear(await bb3.queryFloat("MEAS:CURR?"), 0.5, { abs: 0.01 });
    const [u, i, ...rest] = await measureLoad(bb3, 1);
    assertNear(u, 5, { abs: 0.01 });
    assertNear(i, 0.5, { abs: 0.01 });
    assert.equal(rest.length, 0);
});

test("loads: every type with its parameters", options, async bb3 => {
    assert.equal(await bb3.query("SIMU:SLOT:LOAD:CAT?"), TYPES.join(","));
    await setOutput(bb3, 12, 2);
    // a full battery has more than 12 V
    await bb3.write("VOLT:PROT:STAT OFF");
    for (const type of TYPES) {
        await setLoad(bb3, 1, type);
        assert.equal(await bb3.query("SIMU:SLOT:LOAD? 1"), type);
        const names = (await bb3.query("SIMU:SLOT:LOAD:PAR:CAT? 1")).split(",");
        assert.equal(names.at(-1), "LEAD");
        for (const name of names) {
            for (const limit of ["MIN", "MAX", "DEF"]) {
                const value = await bb3.query(`SIMU:SLOT:LOAD:PAR? 1,${name},${limit}`);
                await bb3.write(`SIMU:SLOT:LOAD:PAR 1,${name},${value}`);
                assert.equal(await bb3.query(`SIMU:SLOT:LOAD:PAR? 1,${name}`), value, `${type} ${name}`);
            }
        }
        await sleep(100);
        const [u, i] = await measureLoad(bb3, 1);
        assert.ok(u >= -0.001 && u < 13 && i >= -0.001 && i < 2.01, `${type}: ${u} V, ${i} A`);
        assertNear(await bb3.queryFloat("MEAS:VOLT?"), u, { abs: 1 });
    }
    // the parameters of a type stay when another one is selected
    await setLoad(bb3, 1, "CAPacitor", { CAPacitance: "470UF" });
    await setLoad(bb3, 1, "LED");
    await setLoad(bb3, 1, "CAPacitor");
    assertNear(await bb3.queryFloat("SIMU:SLOT:LOAD:PAR? 1,CAP"), 470e-6, { rel: 1e-6 });
});

test("loads: parameters out of range", options, async bb3 => {
    await bb3.expectError("SIMU:SLOT:LOAD 6,RES", -222);
    await bb3.expectError("SIMU:SLOT:LOAD 1,FOO", -224);
    await bb3.expectError("SIMU:SLOT:LOAD:PAR 1,CAP,1", -224);
    await bb3.expectError("SIMU:SLOT:LOAD:PAR 1,RES,-1", -222);
    await bb3.expectError("SIMU:SLOT:LOAD:PAR 1,RES,5V", -131);
    await bb3.expectError("SIMU:SLOT:LOAD:PAR 1,LEAD,INF", -222);
    await setLoad(bb3, 1, "ELOad");
    await bb3.expectError("SIMU:SLOT:LOAD:PAR 1,MODE,1", -104);
    assert.equal(await bb3.query("SIMU:SLOT:LOAD:PAR? 1,MODE"), "CC");
    // an open circuit
    await setLoad(bb3, 1, "RES", { RES: "INF" });
    await setOutput(bb3, 5, 1);
    await sleep(100);
    assertNear(await bb3.queryFloat("MEAS:CURR?"), 0, { abs: 0.002 });
});

test("loads: SIMUlator:LOAD of the module selects a resistor", options, async bb3 => {
    await setLoad(bb3, 1, "MOTor");
    await bb3.write("SIMU:SLOT:LOAD:STAT 1,OFF");
    await bb3.write("INST:SEL CH1");
    assert.equal(await bb3.query("SIMU:LOAD?"), "nan");
    await bb3.write("SIMU:LOAD 20");
    assert.equal(await bb3.queryFloat("SIMU:LOAD?"), 20);
    assert.equal(await bb3.query("SIMU:SLOT:LOAD? 1"), "RES");
    assert.equal(await bb3.query("SIMU:SLOT:LOAD:STAT? 1"), "1");
});

test("loads: a capacitor is charged with the set current and keeps its charge", options, async bb3 => {
    await setLoad(bb3, 1, "CAPacitor", { CAPacitance: "100MF", RPAR: "MAX" });
    // 1 A in 0.1 F: 10 V/s
    const start = Date.now();
    await setOutput(bb3, 10, 1);
    await waitForLoad(bb3, 1, ([, , u]) => u > 5, "charged");
    assertNear((Date.now() - start) / 1000, 0.5, { abs: 0.2 });
    assert.equal(await bb3.queryStr("OUTP:MODE?"), "CC");
    await waitForLoad(bb3, 1, ([, , u]) => u > 9.99, "charged");
    await bb3.write("SIMU:SLOT:LOAD:STAT 1,OFF");
    await bb3.write("OUTP OFF");
    await sleep(500);
    assert.ok((await measureLoad(bb3, 1))[2] > 9.9);
    await bb3.write("SIMU:SLOT:LOAD:RES 1");
    assert.equal((await measureLoad(bb3, 1))[2], 0);
});

test("loads: an electronic load in constant power", options, async bb3 => {
    await setLoad(bb3, 1, "ELOad", { MODE: "CP", POWer: 10 });
    await setOutput(bb3, 10, 3);
    await sleep(200);
    assertNear(await bb3.queryFloat("MEAS:CURR?"), 1, { abs: 0.01 });
    await bb3.write("VOLT 20");
    await sleep(200);
    assertNear(await bb3.queryFloat("MEAS:CURR?"), 0.5, { abs: 0.01 });
});

test("loads: the output capacitor holds the voltage in short current peaks", options, async bb3 => {
    // At the top of the sine the noise is often above the current limit: without the
    // capacitor each of these peaks takes the voltage down to 0.
    await setLoad(bb3, 1, "WAVeform", { CURRent: 2, AMPLitude: 1, FREQuency: 2, NOISe: "50MA" });
    await setOutput(bb3, 31, 3.05);
    await sleep(200);
    for (const end = Date.now() + 2000; Date.now() < end; ) {
        assertNear((await measureLoad(bb3, 1))[0], 31, { abs: 3 });
    }
    assertNear(await bb3.queryFloat("MEAS:VOLT?"), 31, { abs: 1 });

    // a longer overload takes it down
    await setLoad(bb3, 1, "WAVeform", { CURRent: 4, AMPLitude: 0, NOISe: 0 });
    await sleep(200);
    assert.ok(await bb3.queryFloat("MEAS:VOLT?") < 1);
    assertNear(await bb3.queryFloat("MEAS:CURR?"), 3.05, { abs: 0.01 });
    assert.equal(await bb3.queryStr("OUTP:MODE?"), "CC");
});

test("loads: a motor turns, the lead resistance takes its voltage", options, async bb3 => {
    await setLoad(bb3, 1, "MOTor", { LEAD: 0.5 });
    await setOutput(bb3, 12, 5);
    const [u, i, speed] = await waitForLoad(bb3, 1, ([, i, speed]) => speed > 1900 && i < 1.1, "at its speed");
    assertNear(await bb3.queryFloat("MEAS:VOLT?"), 12, { abs: 0.02 });
    assertNear(u, 12 - 0.5 * i, { abs: 0.05 });
    // (12 V - 1.5 ohm * 1 A) / 0.05 Vs/rad
    assertNear(speed, 2000, { abs: 60 });
    // the module makes up for the leads
    await bb3.write("VOLT:SENS EXT");
    await sleep(1500);
    assertNear((await measureLoad(bb3, 1))[0], 12, { abs: 0.05 });
    await bb3.write("OUTP OFF");
    await waitForLoad(bb3, 1, ([, , speed]) => speed === 0, "stopped");
});

test("loads: a load stays when the module is changed", options, async bb3 => {
    await setLoad(bb3, 2, "LAMP", { POWer: 5 });
    await bb3.write("SIMU:SLOT:MOD 1,0");
    await bb3.write("SIMU:SLOT:MOD 2,#H999A");
    assert.equal(await bb3.query("SIMU:SLOT:LOAD? 2"), "LAMP");
    assert.equal(await bb3.queryFloat("SIMU:SLOT:LOAD:PAR? 2,POW"), 5);
});

const loadsFile = stateDir => path.join(stateDir, "storage", "simulated_loads.txt");

// The loads that every slot has: the type, whether it is connected, all the parameters of all
// the types. Changes the selected loads.
async function getAllLoads(bb3) {
    const loads = {};
    for (const slot of [1, 2, 5]) {
        const selected = await bb3.query(`SIMU:SLOT:LOAD? ${slot}`);
        const params = {};
        for (const type of TYPES) {
            await bb3.write(`SIMU:SLOT:LOAD ${slot},${type}`);
            for (const name of (await bb3.query(`SIMU:SLOT:LOAD:PAR:CAT? ${slot}`)).split(",")) {
                params[`${type} ${name}`] = await bb3.query(`SIMU:SLOT:LOAD:PAR? ${slot},${name}`);
            }
        }
        await bb3.write(`SIMU:SLOT:LOAD ${slot},${selected}`);
        loads[slot] = { selected, connected: await bb3.query(`SIMU:SLOT:LOAD:STAT? ${slot}`), params };
    }
    return loads;
}

test("loads: the loads and their parameters are kept for the next start", options, async bb3 => {
    const sim = bb3.sim;
    // every parameter of slot 1 differs from its default value
    for (const type of TYPES) {
        await setLoad(bb3, 1, type);
        for (const name of (await bb3.query("SIMU:SLOT:LOAD:PAR:CAT? 1")).split(",")) {
            const def = await bb3.query(`SIMU:SLOT:LOAD:PAR? 1,${name},DEF`);
            const min = await bb3.query(`SIMU:SLOT:LOAD:PAR? 1,${name},MIN`);
            const max = await bb3.query(`SIMU:SLOT:LOAD:PAR? 1,${name},MAX`);
            await bb3.write(`SIMU:SLOT:LOAD:PAR 1,${name},${max === def ? min : max}`);
        }
    }
    // numbers with many digits, the state of the load, no module in the slot 2
    await setLoad(bb3, 1, "RES", { RES: "INF" });
    await setLoad(bb3, 1, "MOTor", { RES: 1.234567, LEAD: 0.0123456 });
    await setLoad(bb3, 1, "BATTery", { SOC: 37.5 });
    // disconnected, no current changes the charge
    await bb3.write("SIMU:SLOT:LOAD:STAT 1,OFF");
    await setLoad(bb3, 2, "WAVeform", { SHAPe: "SQUare" });
    await bb3.write("SIMU:SLOT:LOAD:STAT 2,OFF");
    const loads = await getAllLoads(bb3);
    assert.equal(loads[1].selected, "BATT");
    assert.equal(loads[2].connected, "0");

    await sim.stop(bb3);
    bb3.close();
    let again = await sim.startAgain();
    try {
        assertNear((await measureLoad(again, 1))[2], 37.5, { abs: 0.01 });
        assert.deepEqual(await getAllLoads(again), loads);

        // also when the simulator doesn't shut down
        await setLoad(again, 5, "CAPacitor", { CAPacitance: "470UF" });
        await sleep(500);
        await sim.kill();
        again.close();
        again = await sim.startAgain();
        assert.equal(await again.query("SIMU:SLOT:LOAD? 5"), "CAP");
        assertNear(await again.queryFloat("SIMU:SLOT:LOAD:PAR? 5,CAP"), 470e-6, { rel: 1e-6 });
        assert.equal(await again.query("SIMU:SLOT:LOAD? 1"), "BATT");
        assert.deepEqual(await again.errors(), []);
    } finally {
        await sim.kill();
        again.close();
    }
});

const BROKEN_LOADS_FILE = `[slot1]
	load="CAPacitor"
	connected=1
	CAPacitor.CAPacitance="1e9"
	CAPacitor.ESR="0.5"
	CAPacitor.FOO="1"
	WAVeform.SHAPe="ROUND"
	LED.COUNt=
[slot2]
	load="FOO"
	MOTor.EMF="abc"
	connected=0
[slot9]
	load="LED"
`;

test("loads: values of the stored loads that are not valid are the default ones", { ...options, beforeStart: stateDir => fs.writeFileSync(loadsFile(stateDir), BROKEN_LOADS_FILE) }, async bb3 => {
    assert.equal(await bb3.query("SIMU:SLOT:LOAD? 1"), "CAP");
    assert.equal(await bb3.query("SIMU:SLOT:LOAD:PAR? 1,CAP"), await bb3.query("SIMU:SLOT:LOAD:PAR? 1,CAP,DEF"));
    assert.equal(await bb3.queryFloat("SIMU:SLOT:LOAD:PAR? 1,ESR"), 0.5);
    await setLoad(bb3, 1, "WAVeform");
    assert.equal(await bb3.query("SIMU:SLOT:LOAD:PAR? 1,SHAP"), await bb3.query("SIMU:SLOT:LOAD:PAR? 1,SHAP,DEF"));
    assert.equal(await bb3.query("SIMU:SLOT:LOAD? 2"), "RES");
    assert.equal(await bb3.query("SIMU:SLOT:LOAD:STAT? 2"), "0");
    assert.equal(await bb3.query("SIMU:SLOT:LOAD? 5"), "RES");
});

test("loads: two modules in parallel charge a capacitor", pairOptions, async bb3 => {
    await bb3.write("INST:COUP:TRAC PAR");
    await setLoad(bb3, 1, "CAPacitor", { CAPacitance: "1F" });
    // 8 A in 1 F: 8 V/s
    await setOutput(bb3, 12, 8);
    await waitForLoad(bb3, 1, ([, , u]) => u > 1, "charged");
    assertNear((await measureLoad(bb3, 1))[1], 8, { abs: 0.1 });
    assertNear(await bb3.queryFloat("MEAS:CURR?"), 8, { abs: 0.2 });
    const [, , u] = await waitForLoad(bb3, 1, ([, i]) => i < 0.01, "charged to the end");
    assertNear(u, 12, { abs: 0.05 });
});

test("loads: two modules in series run a motor", pairOptions, async bb3 => {
    await bb3.write("INST:COUP:TRAC SER");
    await setLoad(bb3, 1, "MOTor", { EMF: 0.2 });
    await setOutput(bb3, 60, 4);
    const [u, , speed] = await waitForLoad(bb3, 1, ([, i, speed]) => speed > 2500 && i < 1, "at its speed");
    assertNear(u, 60, { abs: 0.1 });
    assert.ok(speed < 60 / 0.2 * 30 / Math.PI);
});

// the load panel of the simulator window, window coordinates
const LOAD_BUTTON_SLOT_1 = [1188, 890];
const LOAD_BUTTON_SLOT_2 = [1386, 890];
const PANEL_TYPE = [1647, 169];
const TYPE_MOTOR = [1601, 630];
const PANEL_CONNECTED = [1674, 221];
const PANEL_RESET = [1772, 221];
const PANEL_CLOSE = [1811, 123];
const panelParam = row => [1752, 273 + 41 * row];
const STALLED_ON = [1766, 629];
const KEYPAD_1 = [699, 513];
const KEYPAD_0 = [699, 577];
const KEYPAD_OK = [933, 649];

test("loads: the load panel", { slots: { 1: "dcp405plus", 4: "mio168plus" }, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    await setOutput(bb3, 12, 5);

    // no button, there is no module
    await touchWindow(bb3, LOAD_BUTTON_SLOT_2);
    await touchWindow(bb3, PANEL_CONNECTED);
    assert.equal(await bb3.query("SIMU:SLOT:LOAD:STAT? 2"), "1");

    await touchWindow(bb3, LOAD_BUTTON_SLOT_1);
    await touchWindow(bb3, PANEL_TYPE);
    await touchWindow(bb3, TYPE_MOTOR);
    assert.equal(await bb3.query("SIMU:SLOT:LOAD? 1"), "MOT");

    // the load torque (the parameters are in rows): 100 mNm
    await touchWindow(bb3, panelParam(5));
    // the knob does nothing on the display below the keypad
    await bb3.write("SIMU:ENC 1");
    for (const key of [KEYPAD_1, KEYPAD_0, KEYPAD_0, KEYPAD_OK]) {
        await touchWindow(bb3, key);
    }
    assertNear(await bb3.queryFloat("SIMU:SLOT:LOAD:PAR? 1,TORQ"), 0.1, { rel: 1e-5 });

    await touchWindow(bb3, panelParam(6));
    await touchWindow(bb3, STALLED_ON);
    assert.equal(await bb3.query("SIMU:SLOT:LOAD:PAR? 1,STAL"), "ON");
    await bb3.write("SIMU:SLOT:LOAD:PAR 1,STAL,OFF");

    await touchWindow(bb3, PANEL_CONNECTED);
    assert.equal(await bb3.query("SIMU:SLOT:LOAD:STAT? 1"), "0");
    await touchWindow(bb3, PANEL_CONNECTED);
    assert.equal(await bb3.query("SIMU:SLOT:LOAD:STAT? 1"), "1");

    await setLoad(bb3, 1, "BATTery", { SOC: 40 });
    await waitForLoad(bb3, 1, ([, , charge]) => charge > 41, "charged");
    // disconnected, no current changes the charge
    await bb3.write("SIMU:SLOT:LOAD:STAT 1,OFF");
    await touchWindow(bb3, PANEL_RESET);
    assertNear((await measureLoad(bb3, 1))[2], 40, { abs: 0.01 });
    await bb3.write("SIMU:SLOT:LOAD:STAT 1,ON");

    await touchWindow(bb3, PANEL_CLOSE);
    await touchWindow(bb3, PANEL_CONNECTED);
    assert.equal(await bb3.query("SIMU:SLOT:LOAD:STAT? 1"), "1");
});

for (const type of ["SW", "HW"]) {
    test(`loads: a battery trips the ${type} OVP`, options, async bb3 => {
        await setLoad(bb3, 1, "BATTery", { SOC: 50 });
        await bb3.write("SIMU:SLOT:LOAD:STAT 1,OFF");
        await bb3.write("INST:SEL CH1");
        await bb3.write(`VOLT:PROT:TYPE ${type}`);
        // the level is only for SW, HW is 3.3 % above the set voltage
        await bb3.write("VOLT 5");
        await bb3.write("VOLT:PROT 6");
        await bb3.write("VOLT:PROT:STAT ON");
        await setOutput(bb3, 5, 1);

        // no trip without the battery, also when the voltage changes
        for (const u of [10, 3, 5]) {
            await sleep(200);
            await bb3.write(`VOLT ${u}`);
        }
        await bb3.write("VOLT:PROT 6");
        await sleep(300);
        assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "0");
        assert.equal(await bb3.query("OUTP?"), "1");

        await bb3.write("SIMU:SLOT:LOAD:STAT 1,ON");
        await sleep(300);
        assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "1");
        assert.equal(await bb3.query("OUTP?"), "0");

        // the battery is still there: it trips again
        await bb3.write("OUTP:PROT:CLE");
        assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "0");
        await bb3.write("OUTP ON");
        await sleep(300);
        assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "1");

        // not with OVP off: the down programmer sinks from the battery
        await bb3.write("OUTP:PROT:CLE");
        await bb3.write("VOLT:PROT:STAT OFF");
        await bb3.write("OUTP ON");
        await sleep(300);
        assert.equal(await bb3.query("OUTP?"), "1");
        assertNear(await bb3.queryFloat("MEAS:CURR?"), -1, { abs: 0.02 });
    });
}

test("loads: a step with a capacitor doesn't trip the HW OVP", options, async bb3 => {
    await setLoad(bb3, 1, "CAPacitor", { CAPacitance: "1000UF" });
    await bb3.write("INST:SEL CH1");
    assert.equal(await bb3.query("VOLT:PROT:TYPE?"), "HW");
    await bb3.write("VOLT:PROT:STAT ON");
    await setOutput(bb3, 10, 1);
    await bb3.write("VOLT:MODE STEP");
    await bb3.write("CURR:MODE STEP");
    await bb3.write("CURR:TRIG 1");
    await sleep(300);

    const isOn = async what => {
        assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "0", what);
        assert.equal(await bb3.query("OUTP?"), "1", what);
    };
    // the U DAC goes to 0, then ramps in 10 ms
    for (const u of [20, 5, 12]) {
        await bb3.write(`VOLT:TRIG ${u}`);
        await bb3.write("INIT");
        await sleep(300);
        await isOn(`a step to ${u} V`);
        assertNear(await bb3.queryFloat("MEAS:VOLT?"), u, { abs: 0.05 });
    }

    // stopped in the ramp, ABORt turns the output off
    await bb3.write("VOLT:RAMP:DUR 2");
    await bb3.write("VOLT:TRIG 24");
    await bb3.write("INIT");
    await sleep(500);
    await bb3.write("ABOR");
    await sleep(100);
    assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "0");
    assert.equal(await bb3.query("OUTP?"), "0");
    await bb3.write("OUTP ON");
    await sleep(300);
    await isOn("after ABORt");

    // HW OVP is active again: a battery with more than 40 V
    await setLoad(bb3, 1, "BATTery", { CELLs: 12, SOC: 100 });
    await sleep(300);
    assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "1");
    assert.equal(await bb3.query("OUTP?"), "0");
});

async function startWaveform(bb3, shape, frequency, amplitude, offset) {
    await bb3.write("VOLT:MODE FUNC");
    await bb3.write("CURR:MODE FUNC");
    await bb3.write("CURR:FUNC:SHAP DC");
    await bb3.write("CURR:FUNC:AMPL 3");
    await bb3.write(`VOLT:FUNC:SHAP ${shape}`);
    await bb3.write(`VOLT:FUNC:FREQ ${frequency}`);
    await bb3.write(`VOLT:FUNC:AMPL ${amplitude}`);
    await bb3.write(`VOLT:FUNC:OFFS ${offset}`);
    await bb3.write("TRIG:SOUR IMM");
    await bb3.write("INIT");
}

for (const [shape, frequency, amplitude, offset] of [["PULS", 10, 10, 10], ["PULS", 5, 20, 10], ["PULS", 200, 10, 10], ["SAWT", 10, 10, 10], ["TRI", 100, 10, 10], ["SIN", 50, 10, 10]]) {
    test(`loads: a waveform doesn't trip the HW OVP, ${shape} ${frequency} Hz ${amplitude} V`, options, async bb3 => {
        await bb3.write("INST:SEL CH1");
        assert.equal(await bb3.query("VOLT:PROT:TYPE?"), "HW");
        await bb3.write("VOLT:PROT:STAT ON");
        const isOn = async what => {
            assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "0", what);
            assert.equal(await bb3.query("OUTP?"), "1", what);
        };
        // from a set voltage above the waveform
        await setOutput(bb3, 30, 3);
        await startWaveform(bb3, shape, frequency, amplitude, offset);
        await sleep(1000);
        await isOn("10 ohm");
        await setLoad(bb3, 1, "RES", { RES: "INF" });
        await sleep(1000);
        await isOn("no load");
        await setLoad(bb3, 1, "CAPacitor", { CAPacitance: "1000UF" });
        await sleep(1000);
        await isOn("1000 uF");
        // changed while it runs
        await bb3.write("VOLT:FUNC:AMPL 4");
        await bb3.write("VOLT:FUNC:OFFS 3");
        await sleep(500);
        await isOn("a lower waveform");
        await bb3.write("ABOR");
        await sleep(200);
        assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "0", "after ABORt");
    });
}

test("loads: a battery trips the HW OVP in a waveform", options, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:PROT:STAT ON");
    await setLoad(bb3, 1, "BATTery", { CELLs: 12, SOC: 100 });
    await bb3.write("SIMU:SLOT:LOAD:STAT 1,OFF");
    for (const [shape, frequency] of [["PULS", 2], ["SAWT", 2], ["SIN", 1]]) {
        await setOutput(bb3, 5, 3);
        await startWaveform(bb3, shape, frequency, 10, 10);
        await sleep(1200);
        assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "0", shape);
        await bb3.write("SIMU:SLOT:LOAD:STAT 1,ON");
        await sleep(1200);
        assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "1", shape);
        assert.equal(await bb3.query("OUTP?"), "0", shape);
        await bb3.write("SIMU:SLOT:LOAD:STAT 1,OFF");
        await bb3.write("OUTP:PROT:CLE");
        await bb3.write("VOLT:MODE FIX");
        await bb3.write("CURR:MODE FIX");
    }
});

for (const type of ["SER", "PAR"]) {
    test(`loads: a pulse waveform of two coupled modules doesn't trip the HW OVP, ${type}`, pairOptions, async bb3 => {
        await bb3.write(`INST:COUP:TRAC ${type}`);
        await bb3.write("INST:SEL CH1");
        await bb3.write("VOLT:PROT:STAT ON");
        await setOutput(bb3, 30, 3);
        await startWaveform(bb3, "PULS", 10, 15, 15);
        await sleep(2000);
        assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "0");
        assert.equal(await bb3.query("OUTP?"), "1");
    });
}

async function setParallelOutput(bb3) {
    await bb3.write("INST:COUP:TRAC PAR");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:PROT:STAT ON");
    await setLoad(bb3, 1, "RES", { RES: "INF" });
    await setOutput(bb3, 5, 3);
}

// what lifts the common output of two modules in parallel, from 5 V or 10 V
const parallelRises = {
    async "the set voltage"(bb3) {
        for (let i = 0; i < 15; i++) {
            await bb3.write("VOLT 30");
            await sleep(60);
            await bb3.write("VOLT 5");
            await sleep(60);
        }
    },
    async "a STEP"(bb3) {
        for (const command of ["VOLT:MODE STEP", "CURR:MODE STEP", "VOLT:TRIG 30", "CURR:TRIG 3", "TRIG:SOUR IMM"]) {
            await bb3.write(command);
        }
        for (let i = 0; i < 10; i++) {
            await bb3.write("INIT");
            await sleep(80);
            await bb3.write("VOLT 5");
            await sleep(80);
        }
    },
    async "a LIST"(bb3) {
        for (const command of ["VOLT:MODE LIST", "CURR:MODE LIST", "LIST:VOLT 5,30", "LIST:CURR 3", "LIST:DWEL 0.05", "LIST:COUN 20", "TRIG:SOUR IMM", "INIT"]) {
            await bb3.write(command);
        }
        await sleep(2300);
    },
    async "the offset of a waveform"(bb3) {
        await startWaveform(bb3, "SIN", 1, 4, 10);
        await sleep(300);
        for (let i = 0; i < 6; i++) {
            await bb3.write("VOLT:FUNC:OFFS 25");
            await sleep(200);
            await bb3.write("VOLT:FUNC:OFFS 10");
            await sleep(200);
        }
    },
};

for (const name in parallelRises) {
    test(`loads: ${name} of two modules in parallel doesn't trip the HW OVP`, pairOptions, async bb3 => {
        await setParallelOutput(bb3);
        await parallelRises[name](bb3);
        assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "0");
        assert.equal(await bb3.query("SYST:ERR?"), '0,"No error"');
    });
}

test("loads: a battery trips the HW OVP of two modules in parallel", pairOptions, async bb3 => {
    await setParallelOutput(bb3);
    await bb3.write("VOLT 10");
    await sleep(300);
    assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "0");
    await setLoad(bb3, 1, "BATTery", { CELLs: 12, SOC: 100 });
    await sleep(300);
    assert.equal(await bb3.query("VOLT:PROT:TRIP?"), "1");
    assert.equal(await bb3.query("OUTP?"), "0");
});

test("loads: both modules in series take a change of the running waveform", pairOptions, async bb3 => {
    await bb3.write("INST:COUP:TRAC SER");
    await setLoad(bb3, 1, "RES", { RES: 100 });
    await setOutput(bb3, 5, 3);
    await startWaveform(bb3, "SIN", 1, 1, 10);
    for (const offset of [40, 20, 60]) {
        await bb3.write(`VOLT:FUNC:OFFS ${offset}`);
        await sleep(400);
        const u = Number(await bb3.query("MEAS:VOLT?"));
        assert.ok(Math.abs(u - offset) < 0.7, `${u} V, offset ${offset} V`);
    }
});
