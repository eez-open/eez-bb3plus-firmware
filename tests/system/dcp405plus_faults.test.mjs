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

// The errors of the DCP405+ power stage that refuse to turn the output on:
// a power fault (the PWRGOOD signal of the pre-regulator, SIMUlator:PWRGood)
// and an external voltage on the terminals (SIMUlator:EXTernal:VOLTage), over
// SCPI and with a tap on the output of the slot view (the module flow
// channel_toggle_output), and a faulted channel in the function generator.
// Also the down programmer that goes off with an external voltage on the
// output that is off.

import assert from "node:assert/strict";
import fs from "node:fs";
import net from "node:net";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { MENU_FUNCTION_GENERATOR, openMainMenu, touch, waitForGui } from "../lib/gui.mjs";

const slots = { 1: "dcp405plus", 2: "dcp405plus" };

const options = {
    slots,
    simOnly: true,
    // the flow errors are checked in the debug log
    beforeStart: stateDir => {
        fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[debug_log]\n\tlevel=1\n");
    }
};

// display coordinates of the output (the OFF / ON tile) of the slot views on
// the main page, by slot
const OUTPUT_TILE = { 1: [133, 225], 2: [400, 225] };

// after the start of the GUI
async function tapOutput(bb3, slot) {
    await waitForGui(bb3);
    await touch(bb3, OUTPUT_TILE[slot]);
}

// display coordinates of the function generator page and of its select
// channels page (the rows of the resources 101 U, 101 I, 201 U, 201 I)
const FUNCGEN_START = [603, 453];
const FUNCGEN_SELECT_CHANNELS = [435, 453];
const SELECT_CHANNELS_ROW_201_U = [100, 150];
const SELECT_CHANNELS_SET = [697, 453];
const TOAST_CLOSE = [398, 145];

const SCPI_ERROR_FAULT_DETECTED = -260;
const SCPI_ERROR_EXTERNAL_VOLTAGE_DETECTED = 510;

function debugLog(bb3, category) {
    const dir = path.join(bb3.sim.stateDir, "storage", "Debug");
    const records = [];
    for (const file of fs.readdirSync(dir).filter(name => name.endsWith(".jsonl")).sort()) {
        for (const line of fs.readFileSync(path.join(dir, file), "utf8").split("\n")) {
            if (line) {
                const record = JSON.parse(line);
                if (record.cat === category) {
                    records.push(record);
                }
            }
        }
    }
    return records;
}

// the debug log is written in the background
async function waitForDebugLog(bb3, category, filter) {
    let records = [];
    for (let i = 0; i < 20 && records.length === 0; i++) {
        await sleep(250);
        records = debugLog(bb3, category).filter(filter);
    }
    return records;
}

// BB3+ polls the status of the module, the fault comes within a while as an
// error of the SCPI connection (and an event); after the start of BB3+ only
// when the AC power of the modules is on (power_channels.cpp)
async function expectFaultError(bb3, channel) {
    const err = await bb3.waitForError(SCPI_ERROR_FAULT_DETECTED);
    assert.equal(err.errors[0][1], `Fault detected;${channel}`);
}

test("dcp405+ power fault: the output goes off and can't be turned on", options, async bb3 => {
    await bb3.write("INST CH2");
    await bb3.write("OUTP ON");
    assert.equal(await bb3.queryInt("OUTP?"), 1);

    await bb3.write("SIMU:PWRG OFF");
    assert.equal(await bb3.queryInt("SIMU:PWRG?"), 0);
    await expectFaultError(bb3, "(@201)");
    assert.equal(await bb3.queryInt("OUTP?"), 0);
    await bb3.expectError("OUTP ON", SCPI_ERROR_FAULT_DETECTED);

    // the other module is not affected
    await bb3.write("OUTP ON,(@101)");
    assert.equal(await bb3.queryInt("OUTP? (@101)"), 1);

    const events = await waitForDebugLog(bb3, "event", record => record.id === SCPI_ERROR_FAULT_DETECTED);
    assert.equal(events.length, 1, JSON.stringify(events));

    await bb3.write("SIMU:PWRG ON");
    await sleep(500);
    await bb3.write("OUTP ON");
    assert.equal(await bb3.queryInt("OUTP?"), 1);
});

test("dcp405+ power fault: a tap on the output shows the fault, the output stays off", options, async bb3 => {
    await bb3.write("INST CH2");
    await bb3.write("SIMU:PWRG OFF");
    await expectFaultError(bb3, "(@201)");

    await tapOutput(bb3, 2);
    assert.equal(await bb3.queryInt("OUTP? (@201)"), 0);
});

test("dcp405+ external voltage: the output can't be turned on", options, async bb3 => {
    await bb3.write("INST CH2");
    await bb3.write("SIMU:EXT:VOLT 41");
    assertNear(await bb3.queryFloat("SIMU:EXT:VOLT?"), 41);
    await sleep(500);
    assertNear(await bb3.queryFloat("MEAS:VOLT?"), 41, { abs: 0.1 });
    // the down programmer, on also with the output off, sinks from the source
    assertNear(await bb3.queryFloat("MEAS:CURR?"), -1, { abs: 0.01 });
    await bb3.expectError("OUTP ON", SCPI_ERROR_EXTERNAL_VOLTAGE_DETECTED);
    assert.equal(await bb3.queryInt("OUTP?"), 0);

    // the ADC saturates at its full scale
    await bb3.write("SIMU:EXT:VOLT 60");
    await sleep(500);
    assertNear(await bb3.queryFloat("MEAS:VOLT?"), 41.333, { abs: 0.1 });
    await bb3.expectError("SIMU:EXT:VOLT 61", -222);

    // up to 40 V the output can be turned on
    await bb3.write("SIMU:EXT:VOLT 30");
    await sleep(500);
    await bb3.write("OUTP ON");
    assert.equal(await bb3.queryInt("OUTP?"), 1);
    await bb3.write("OUTP OFF");

    await bb3.write("SIMU:EXT:VOLT DEF");
    assertNear(await bb3.queryFloat("SIMU:EXT:VOLT?"), 0);
});

// The down programmer is on with the output off: it discharges the output. A
// voltage still on the output 3 s later comes from an external source, the down
// programmer goes off (it doesn't sink from the source) until the output is
// turned on or the voltage goes away.
test("dcp405+ external voltage: the down programmer goes off after 3 s", options, async bb3 => {
    await bb3.write("INST CH2");

    // a plain output off discharges the output, the down programmer stays on
    await bb3.write("VOLT 10");
    await bb3.write("OUTP ON");
    await sleep(500);
    await bb3.write("OUTP OFF");
    await sleep(4000);
    await bb3.write("SIMU:EXT:VOLT 12");
    await sleep(500);
    assertNear(await bb3.queryFloat("MEAS:CURR?"), -1, { abs: 0.01 });

    // the source is still there 3 s later
    await sleep(3000);
    assertNear(await bb3.queryFloat("MEAS:VOLT?"), 12, { abs: 0.1 });
    assertNear(await bb3.queryFloat("MEAS:CURR?"), 0, { abs: 0.01 });
    const isDpOffEvent = record => record.msg === "Ch2 Down prog. off: ext. voltage";
    let events = await waitForDebugLog(bb3, "event", isDpOffEvent);
    assert.equal(events.length, 1, JSON.stringify(events));

    // the source removed: on again
    await bb3.write("SIMU:EXT:VOLT 0");
    await sleep(500);
    await bb3.write("SIMU:EXT:VOLT 12");
    await sleep(500);
    assertNear(await bb3.queryFloat("MEAS:CURR?"), -1, { abs: 0.01 });

    // off again, the output enable turns it on
    await sleep(3000);
    assertNear(await bb3.queryFloat("MEAS:CURR?"), 0, { abs: 0.01 });
    await sleep(500);
    events = debugLog(bb3, "event").filter(isDpOffEvent);
    assert.equal(events.length, 2, JSON.stringify(events));
    await bb3.write("OUTP ON");
    assert.equal(await bb3.queryInt("OUTP?"), 1);
    await bb3.write("OUTP OFF");
    await sleep(500);
    assertNear(await bb3.queryFloat("MEAS:CURR?"), -1, { abs: 0.01 });

    await bb3.write("SIMU:EXT:VOLT DEF");
});

test("dcp405+ external voltage: a tap on the output shows the error of the module in slot 2", options, async bb3 => {
    await bb3.write("INST CH2");
    await bb3.write("SIMU:EXT:VOLT 41");
    await sleep(500);

    await tapOutput(bb3, 2);
    assert.equal(await bb3.queryInt("OUTP? (@201)"), 0);

    // the flow turns the output on with OUTPut ON for the channel of its
    // module (slot_number in an action of the module flow) and shows the error
    const errors = await waitForDebugLog(bb3, "flow", record => record.sev === "error");
    assert.equal(errors.length, 1, JSON.stringify(errors));
    assert.ok(errors[0].msg.includes("510"), errors[0].msg);
});

test("dcp405+ a tap on the output of the module in slot 2 turns its output on", options, async bb3 => {
    await tapOutput(bb3, 2);
    // the flow runs OUTPut ON, later on a loaded machine
    let output = 0;
    for (let i = 0; i < 20 && output !== 1; i++) {
        output = await bb3.queryInt("OUTP? (@201)");
        if (output !== 1) {
            await sleep(250);
        }
    }
    assert.equal(output, 1);
    assert.equal(await bb3.queryInt("OUTP? (@101)"), 0);
});

test("dcp405+ power fault: the error goes to an idle connection when it happens", options, async bb3 => {
    // a second connection that sends nothing after the power on errors
    const socket = net.connect({ host: bb3.host, port: bb3.port });
    let received = "";
    socket.on("data", data => {
        received += data.toString("latin1");
    });
    socket.on("error", () => {});
    try {
        await new Promise(resolve => socket.once("connect", resolve));
        socket.write("*WAI;*OPC?\r\n");
        await sleep(1000);
        received = "";

        await bb3.write("INST CH2");
        await bb3.write("SIMU:PWRG OFF");
        await sleep(1000);
        assert.match(received, /^\*\*ERROR(?: \[[^\]]*\])?: -260,"Fault detected;\(@201\)"\r\n$/);

        // the next command of the other connection doesn't get it again
        await bb3.expectError("*WAI", SCPI_ERROR_FAULT_DETECTED);
        await bb3.write("SIMU:PWRG ON");
        assert.deepEqual(await bb3.errors(), []);
    } finally {
        socket.destroy();
    }
});

test("dcp405+ power fault: INITiate with the channel in the function generator fails", options, async bb3 => {
    await bb3.write("INST CH2");
    await bb3.write("VOLT:MODE FUNC");
    await bb3.write("CURR:MODE FUNC");
    await bb3.write("SIMU:PWRG OFF");
    await expectFaultError(bb3, "(@201)");

    await bb3.expectError("INIT", SCPI_ERROR_FAULT_DETECTED);

    // a channel in the fixed mode doesn't take part
    await bb3.write("SIMU:PWRG ON");
    await sleep(500);
    await bb3.write("VOLT:MODE FIX");
    await bb3.write("CURR:MODE FIX");
    await bb3.write("INST CH1");
    await bb3.write("VOLT:MODE FUNC");
    await bb3.write("CURR:MODE FUNC");
    await bb3.write("INST CH2");
    await bb3.write("SIMU:PWRG OFF");
    await expectFaultError(bb3, "(@201)");
    await bb3.write("INIT");
    await bb3.write("ABOR");
});

test("dcp405+ power fault: Start of the function generator page fails, the trigger stays idle", options, async bb3 => {
    await bb3.write("INST CH2");
    await bb3.write("VOLT:MODE FUNC");
    await bb3.write("CURR:MODE FUNC");
    await openMainMenu(bb3);
    await touch(bb3, MENU_FUNCTION_GENERATOR);

    // the page shows the channel, read before the fault
    await bb3.write("SIMU:PWRG OFF");
    await expectFaultError(bb3, "(@201)");
    await touch(bb3, TOAST_CLOSE);

    await touch(bb3, FUNCGEN_START);
    // the trigger is idle: after Start that initiated it, INIT would be -213
    // (Init ignored)
    await bb3.expectError("INIT", SCPI_ERROR_FAULT_DETECTED);
});

test("dcp405+ power fault: the state can be read and the fixed mode set, the other settings are refused", options, async bb3 => {
    await bb3.write("INST CH2");
    await bb3.write("VOLT 5");
    await bb3.write("VOLT:MODE FUNC");
    await bb3.write("CURR:MODE FUNC");
    await bb3.write("SIMU:PWRG OFF");
    await expectFaultError(bb3, "(@201)");

    assertNear(await bb3.queryFloat("VOLT?"), 5);
    assert.match(await bb3.query("VOLT:MODE?"), /^FUNC/);
    await bb3.expectError("VOLT 6", SCPI_ERROR_FAULT_DETECTED);
    await bb3.expectError("VOLT:MODE STEP", SCPI_ERROR_FAULT_DETECTED);

    await bb3.write("VOLT:MODE FIX");
    await bb3.write("CURR:MODE FIX");
    assert.match(await bb3.query("VOLT:MODE?"), /^FIX/);
    assert.match(await bb3.query("CURR:MODE?"), /^FIX/);
});

test("dcp405+ power fault: the channel can be taken out of the function generator", options, async bb3 => {
    await bb3.write("INST CH2");
    await bb3.write("VOLT:MODE FUNC");
    await bb3.write("CURR:MODE FUNC");
    await bb3.write("SIMU:PWRG OFF");
    await expectFaultError(bb3, "(@201)");
    // the toast of the fault takes the input
    await touch(bb3, TOAST_CLOSE);

    await openMainMenu(bb3);
    await touch(bb3, MENU_FUNCTION_GENERATOR);
    await touch(bb3, FUNCGEN_SELECT_CHANNELS);
    // U and I of the channel together
    await touch(bb3, SELECT_CHANNELS_ROW_201_U);
    await touch(bb3, SELECT_CHANNELS_SET);

    assert.match(await bb3.query("VOLT:MODE?"), /^FIX/);
    assert.match(await bb3.query("CURR:MODE?"), /^FIX/);
    assert.deepEqual(await bb3.errors(), []);
});
