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

// Remote programming of the DCP405+: the RProg input on the front panel
// (SIMUlator:VOLTage:PROGram:EXTernal, 0 to 2.5 V for 0 to the full scale)
// sets the voltage (VOLTage:PROGram) or the current (CURRent:PROGram), never
// both. The hardware gives the control loop the lower of the DAC value and
// the input, so the limit of the programmed value is the max of the input.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";

const options = {
    slots: { 1: "dcp405plus" },
    simOnly: true,
    // the events are checked in the debug log
    beforeStart: stateDir => {
        fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[debug_log]\n\tlevel=1\n");
    }
};

const SCPI_ERROR_EXECUTION_ERROR = -200;
const SCPI_ERROR_SETTINGS_CONFLICT = -221;
const SCPI_ERROR_FAULT_DETECTED = -260;
const SCPI_ERROR_POWER_LIMIT_EXCEEDED = 150;
const SCPI_ERROR_CANNOT_INIT_TRIGGER_WHILE_RPROG_IS_ENABLED = 202;

// the full scale of the DACs, the input of 2.5 V
const U_FULL_SCALE = 41.333;
const I_FULL_SCALE = 5;

// the output follows a change after the DAC ticks and the measurement
async function measure(bb3, query) {
    await sleep(500);
    return bb3.queryFloat(query);
}

// a module page sets the field: it reaches the module in the next frames
async function setFieldAsPage(bb3, field, value) {
    await bb3.write(`DEBU:MOD:FIEL 1,"${field}",${value}`);
    await sleep(200);
}

// The LEDs of the remote programming: the hardware lights them while the DAC
// value is above the input, i.e. the input is the one in use
async function expectLeds(bb3, expected) {
    let leds;
    for (let i = 0; i < 20; i++) {
        const lines = await bb3.query("DIAG:INFO:ADC? (@101)");
        leds = lines.match(/LED_RPV=(\d) LED_RPC=(\d)/)?.slice(1).map(Number);
        if (leds && leds[0] === expected.rpv && leds[1] === expected.rpc) {
            return;
        }
        await sleep(100);
    }
    assert.fail(`expected RPV, RPC ${expected.rpv}, ${expected.rpc}, the LEDs are ${leds}`);
}

// The output turns on without an overshoot only if the U DAC was at 0 before
// it, long enough for the control loop (3 ms, one DAC tick of tolerance)
async function expectDacWasZeroAtOutputEnable(bb3) {
    const lines = await bb3.query("DIAG:INFO:ADC? (@101)");
    const time = Number(lines.match(/OE_U_DAC_0=(\d+) us/)[1]);
    assert.ok(time >= 2800, `the U DAC was at 0 for ${time} us`);
}

function eventTexts(bb3) {
    const dir = path.join(bb3.sim.stateDir, "storage", "Debug");
    const texts = [];
    for (const file of fs.readdirSync(dir).filter(name => name.endsWith(".jsonl")).sort()) {
        for (const line of fs.readFileSync(path.join(dir, file), "utf8").split("\n")) {
            if (line) {
                const record = JSON.parse(line);
                if (record.cat === "event") {
                    texts.push(record.msg);
                }
            }
        }
    }
    return texts;
}

// BB3+ polls the events of the module, the debug log is written in the
// background
async function expectEvents(bb3, expected) {
    let texts = [];
    for (let i = 0; i < 20; i++) {
        texts = eventTexts(bb3);
        if (expected.every(text => texts.some(t => t.includes(text)))) {
            return;
        }
        await sleep(250);
    }
    assert.fail(`expected ${JSON.stringify(expected)} in ${JSON.stringify(texts)}`);
}

test("dcp405+ remote voltage programming: the input sets the voltage, at most the voltage limit", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SIMU:LOAD 1000");
    await bb3.write("CURR 1");
    await bb3.write("OUTP ON");

    await bb3.write("VOLT:PROG EXT");
    assert.equal(await bb3.queryInt("VOLT:PROG?"), 1);
    assert.equal(await bb3.queryInt("CURR:PROG?"), 0);
    assertNear(await bb3.queryFloat("VOLT:LIM?"), 40);
    assertNear(await bb3.queryFloat("VOLT?"), 40);
    assertNear(await bb3.queryFloat("VOLT:PROT?"), 40);
    assert.equal(await bb3.queryInt("VOLT:PROT:STAT?"), 1);
    assertNear(await bb3.queryFloat("POW:LIM?"), 155);
    assertNear(await bb3.queryFloat("CURR?"), 1);

    assertNear(await measure(bb3, "MEAS:VOLT?"), 0, { abs: 0.01 });
    await bb3.write("SIMU:VOLT:PROG:EXT 1.25");
    assertNear(await bb3.queryFloat("SIMU:VOLT:PROG:EXT?"), 1.25);
    assertNear(await measure(bb3, "MEAS:VOLT?"), 1.25 / 2.5 * U_FULL_SCALE, { abs: 0.05 });

    // the voltage limit is the max of the input, both ways
    await bb3.write("VOLT:LIM 10");
    assertNear(await bb3.queryFloat("VOLT?"), 10);
    assertNear(await measure(bb3, "MEAS:VOLT?"), 10, { abs: 0.05 });
    await bb3.write("VOLT:LIM 30");
    assertNear(await bb3.queryFloat("VOLT?"), 30);
    assertNear(await measure(bb3, "MEAS:VOLT?"), 1.25 / 2.5 * U_FULL_SCALE, { abs: 0.05 });

    // the current is set as before
    await bb3.write("CURR 0.5");
    assertNear(await bb3.queryFloat("CURR?"), 0.5);

    await bb3.expectError("VOLT 5", SCPI_ERROR_EXECUTION_ERROR);
    await bb3.expectError("APPL (@101),5", SCPI_ERROR_EXECUTION_ERROR);
    await bb3.expectError("POW:LIM 100", SCPI_ERROR_EXECUTION_ERROR);
    await bb3.expectError("CURR:PROG EXT", SCPI_ERROR_SETTINGS_CONFLICT);
    await bb3.expectError('CAL ON,"eezbb3"', SCPI_ERROR_SETTINGS_CONFLICT);
    assert.equal(await bb3.queryInt("CURR:PROG?"), 0);

    await bb3.write("VOLT:PROG INT");
    assert.equal(await bb3.queryInt("VOLT:PROG?"), 0);
    assertNear(await bb3.queryFloat("VOLT?"), 0);
    assertNear(await measure(bb3, "MEAS:VOLT?"), 0, { abs: 0.01 });
    await bb3.write("VOLT 5");
    assertNear(await measure(bb3, "MEAS:VOLT?"), 5, { abs: 0.05 });

    await expectEvents(bb3, ["Remote voltage prog. enabled", "Remote voltage prog. disabled"]);
});

test("dcp405+ remote current programming: the input sets the current, the voltage can be set", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SIMU:LOAD 1");
    await bb3.write("VOLT 10");
    await bb3.write("CURR 2");
    await bb3.write("CURR:PROT:STAT ON");
    await bb3.write("OUTP ON");

    await bb3.write("CURR:PROG EXT");
    assert.equal(await bb3.queryInt("CURR:PROG?"), 1);
    assert.equal(await bb3.queryInt("VOLT:PROG?"), 0);
    assertNear(await bb3.queryFloat("SENS:CURR:RANG?"), 5);
    assertNear(await bb3.queryFloat("CURR:LIM?"), 5);
    assertNear(await bb3.queryFloat("CURR?"), 5);
    assert.equal(await bb3.queryInt("CURR:PROT:STAT?"), 0);
    assertNear(await bb3.queryFloat("POW:LIM?"), 155);
    assertNear(await bb3.queryFloat("VOLT?"), 10);

    // 10 V into 1 ohm wants 10 A, CC at the current of the input
    await bb3.write("SIMU:VOLT:PROG:EXT 0.5");
    assertNear(await measure(bb3, "MEAS:CURR?"), 0.5 / 2.5 * I_FULL_SCALE, { abs: 0.01 });

    // the current limit is the max of the input, both ways
    await bb3.write("CURR:LIM 0.5");
    assertNear(await measure(bb3, "MEAS:CURR?"), 0.5, { abs: 0.01 });
    await bb3.write("CURR:LIM 5");
    assertNear(await bb3.queryFloat("CURR?"), 5);
    assertNear(await measure(bb3, "MEAS:CURR?"), 1, { abs: 0.01 });

    // the voltage up to the power limit at the max current
    await bb3.write("VOLT 20");
    assertNear(await bb3.queryFloat("VOLT?"), 20);
    await bb3.expectError("VOLT 35", SCPI_ERROR_POWER_LIMIT_EXCEEDED);
    await bb3.write("APPL (@101),12");
    assertNear(await bb3.queryFloat("VOLT?"), 12);

    await bb3.expectError("CURR 1", SCPI_ERROR_EXECUTION_ERROR);
    await bb3.expectError("APPL (@101),12,1", SCPI_ERROR_EXECUTION_ERROR);
    await bb3.expectError("POW:LIM 100", SCPI_ERROR_EXECUTION_ERROR);
    await bb3.expectError("SENS:CURR:RANG 0.05", SCPI_ERROR_SETTINGS_CONFLICT);
    await bb3.expectError("VOLT:PROG EXT", SCPI_ERROR_SETTINGS_CONFLICT);
    await bb3.expectError('CAL ON,"eezbb3"', SCPI_ERROR_SETTINGS_CONFLICT);

    await bb3.write("CURR:PROG INT");
    assert.equal(await bb3.queryInt("CURR:PROG?"), 0);
    assertNear(await bb3.queryFloat("CURR?"), 0);
    // the range stays fixed
    assertNear(await bb3.queryFloat("SENS:CURR:RANG?"), 5);

    await expectEvents(bb3, ["Remote current prog. enabled", "Remote current prog. disabled"]);
});

test("dcp405+ remote current programming: the voltage is lowered to the power limit", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("VOLT 40");
    await bb3.write("CURR:PROG EXT");
    // 155 W / 5 A
    assertNear(await bb3.queryFloat("VOLT?"), 31);
});

test("dcp405+ remote current programming in the 50 mA range", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SIMU:LOAD 1000");
    await bb3.write("VOLT 10");
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("OUTP ON");
    await bb3.write("CURR:PROG EXT");
    assertNear(await bb3.queryFloat("SENS:CURR:RANG?"), 0.05);
    assertNear(await bb3.queryFloat("CURR?"), 0.05);

    // 10 V into 1000 ohm wants 10 mA
    await bb3.write("SIMU:VOLT:PROG:EXT 0.25");
    assertNear(await measure(bb3, "MEAS:CURR?"), 0.005, { abs: 0.0002 });
    await bb3.write("SIMU:VOLT:PROG:EXT 2.5");
    assertNear(await measure(bb3, "MEAS:CURR?"), 0.01, { abs: 0.0002 });
});

test("dcp405+ remote voltage programming: the LED is on also with the output off", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SIMU:LOAD 1000");
    await bb3.write("CURR 1");
    await bb3.write("SIMU:VOLT:PROG:EXT 1.25");
    await expectLeds(bb3, { rpv: 0, rpc: 0 });

    await bb3.write("VOLT:PROG EXT");
    await expectLeds(bb3, { rpv: 1, rpc: 0 });
    assertNear(await measure(bb3, "MEAS:VOLT?"), 0, { abs: 0.01 });

    // the input above the voltage limit is not the one in use
    await bb3.write("VOLT:LIM 10");
    await expectLeds(bb3, { rpv: 0, rpc: 0 });
    await bb3.write("VOLT:LIM 40");
    await expectLeds(bb3, { rpv: 1, rpc: 0 });

    // on and off, more than once
    for (let i = 0; i < 3; i++) {
        await bb3.write("OUTP ON");
        assertNear(await measure(bb3, "MEAS:VOLT?"), 1.25 / 2.5 * U_FULL_SCALE, { abs: 0.05 });
        await expectLeds(bb3, { rpv: 1, rpc: 0 });
        await expectDacWasZeroAtOutputEnable(bb3);
        await bb3.write("OUTP OFF");
        assertNear(await measure(bb3, "MEAS:VOLT?"), 0, { abs: 0.01 });
        await expectLeds(bb3, { rpv: 1, rpc: 0 });
    }
    assert.equal(await bb3.queryInt("VOLT:PROT:TRIP?"), 0);

    // the set voltage as before, the output on right after it is turned off
    await bb3.write("VOLT:PROG INT;:VOLT 5;:OUTP ON");
    await expectDacWasZeroAtOutputEnable(bb3);
    await expectLeds(bb3, { rpv: 0, rpc: 0 });
    assertNear(await measure(bb3, "MEAS:VOLT?"), 5, { abs: 0.05 });

    // *RST with it on
    await bb3.write("OUTP OFF");
    await bb3.write("VOLT:PROG EXT");
    await expectLeds(bb3, { rpv: 1, rpc: 0 });
    await bb3.write("*RST");
    await expectLeds(bb3, { rpv: 0, rpc: 0 });
});

test("dcp405+ remote current programming: the LED is on also with the output off", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SIMU:LOAD 1");
    await bb3.write("VOLT 10");
    await bb3.write("SIMU:VOLT:PROG:EXT 0.5");

    await bb3.write("CURR:PROG EXT");
    await expectLeds(bb3, { rpv: 0, rpc: 1 });
    assertNear(await measure(bb3, "MEAS:VOLT?"), 0, { abs: 0.01 });

    for (let i = 0; i < 2; i++) {
        await bb3.write("OUTP ON");
        assertNear(await measure(bb3, "MEAS:CURR?"), 0.5 / 2.5 * I_FULL_SCALE, { abs: 0.01 });
        await expectLeds(bb3, { rpv: 0, rpc: 1 });
        await bb3.write("OUTP OFF");
        assertNear(await measure(bb3, "MEAS:VOLT?"), 0, { abs: 0.01 });
        await expectLeds(bb3, { rpv: 0, rpc: 1 });
    }

    // in the 50 mA range
    await bb3.write("CURR:PROG INT");
    await expectLeds(bb3, { rpv: 0, rpc: 0 });
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("CURR:PROG EXT");
    await expectLeds(bb3, { rpv: 0, rpc: 1 });
    await bb3.write("OUTP ON");
    assertNear(await measure(bb3, "MEAS:CURR?"), 0.5 / 2.5 * 0.05, { abs: 0.0002 });
});

test("dcp405+ remote voltage programming: an external source on the output that is off", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SIMU:VOLT:PROG:EXT 1.25");
    await bb3.write("SIMU:EXT:VOLT 12");
    await sleep(500);

    // the DAC stays at 0 while the output is not discharged
    await bb3.write("VOLT:PROG EXT");
    await sleep(500);
    await expectLeds(bb3, { rpv: 0, rpc: 0 });
    await bb3.write("SIMU:EXT:VOLT 0");
    await expectLeds(bb3, { rpv: 1, rpc: 0 });
});

test("dcp405+ remote voltage programming: the down programmer sinks with the output off", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SIMU:VOLT:PROG:EXT 1.25");
    await bb3.write("VOLT:PROG EXT");
    await expectLeds(bb3, { rpv: 1, rpc: 0 });

    // the U DAC is above the voltage of the battery
    await bb3.write("SIMU:SLOT:LOAD 1,BATT");
    assertNear(await measure(bb3, "MEAS:CURR?"), -1, { abs: 0.05 });
});

test("dcp405+ remote programming: INITiate is refused, a run is aborted", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("VOLT:TRIG 5");
    await bb3.write("CURR:TRIG 1");
    await bb3.write("VOLT:MODE STEP");
    await bb3.write("CURR:MODE STEP");
    await bb3.write("OUTP ON");

    await bb3.write("CURR:PROG EXT");
    await bb3.expectError("INIT", SCPI_ERROR_CANNOT_INIT_TRIGGER_WHILE_RPROG_IS_ENABLED);
    await bb3.write("CURR:PROG INT");

    // initiated, waiting for the trigger: turning it on aborts the run
    await bb3.write("TRIG:SOUR BUS");
    await bb3.write("INIT");
    await bb3.write("VOLT:PROG EXT");
    try {
        await bb3.write("*TRG");
    } catch {
        await bb3.errors();
    }
    await sleep(300);
    assertNear(await bb3.queryFloat("VOLT?"), 40);
    assert.equal(await bb3.queryInt("VOLT:PROG?"), 1);
    await bb3.write("ABOR");
});

test("dcp405+ remote programming: never both, the field of the other one is refused", options, async bb3 => {
    await bb3.write("INST CH1");
    await setFieldAsPage(bb3, "rprog", 1);
    assert.equal(await bb3.queryInt("VOLT:PROG?"), 1);
    await setFieldAsPage(bb3, "iprog", 1);
    assert.equal(await bb3.queryInt("CURR:PROG?"), 0);
    // off for the other one changes nothing
    await setFieldAsPage(bb3, "iprog", 0);
    assert.equal(await bb3.queryInt("VOLT:PROG?"), 1);

    await setFieldAsPage(bb3, "rprog", 0);
    await setFieldAsPage(bb3, "iprog", 1);
    assert.equal(await bb3.queryInt("CURR:PROG?"), 1);
    assert.equal(await bb3.queryInt("VOLT:PROG?"), 0);

    // the set current is refused, the range only to another fixed one (a
    // profile recall), BEST is refused
    await setFieldAsPage(bb3, "i.set", 1);
    assertNear(await bb3.queryFloat("CURR?"), 5);
    await setFieldAsPage(bb3, "current_range_selection", 0);
    assertNear(await bb3.queryFloat("SENS:CURR:RANG?"), 5);
    await setFieldAsPage(bb3, "current_range_selection", 2);
    assertNear(await bb3.queryFloat("SENS:CURR:RANG?"), 0.05);
    assertNear(await bb3.queryFloat("CURR?"), 0.05);
});

test("dcp405+ remote programming: refused while calibrating", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write('CAL ON,"eezbb3"');
    await bb3.expectError("VOLT:PROG EXT", SCPI_ERROR_SETTINGS_CONFLICT);
    await bb3.expectError("CURR:PROG EXT", SCPI_ERROR_SETTINGS_CONFLICT);
    await bb3.write('CAL OFF,"eezbb3"');
    await bb3.write("VOLT:PROG EXT");
    assert.equal(await bb3.queryInt("VOLT:PROG?"), 1);
});

test("dcp405+ remote programming: *RST and a power fault turn it off", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("VOLT:PROG EXT");
    await bb3.write("*RST");
    assert.equal(await bb3.queryInt("VOLT:PROG?"), 0);

    await bb3.write("CURR:PROG EXT");
    await bb3.write("SIMU:PWRG OFF");
    await bb3.waitForError(SCPI_ERROR_FAULT_DETECTED);
    assert.equal(await bb3.queryInt("CURR:PROG?"), 0);
    await bb3.expectError("CURR:PROG EXT", SCPI_ERROR_FAULT_DETECTED);

    await bb3.write("SIMU:PWRG ON");
    await sleep(500);
    await bb3.write("CURR:PROG EXT");
    assert.equal(await bb3.queryInt("CURR:PROG?"), 1);
});

test("dcp405+ remote programming: saved in the profile", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("VOLT 7");
    await bb3.write("CURR 2");
    await bb3.write("*SAV 1");
    await bb3.write("SENS:CURR:RANG 0.05");
    await bb3.write("CURR:PROG EXT");
    await bb3.write("CURR:LIM 0.03");
    await bb3.write("*SAV 2");

    // off -> on, in the 50 mA range
    await bb3.write("*RST");
    await bb3.write("*RCL 2");
    await sleep(500);
    assert.equal(await bb3.queryInt("CURR:PROG?"), 1);
    assertNear(await bb3.queryFloat("SENS:CURR:RANG?"), 0.05);
    assertNear(await bb3.queryFloat("CURR:LIM?"), 0.03);
    assertNear(await bb3.queryFloat("CURR?"), 0.03);

    // on -> off, the set values of the profile
    await bb3.write("*RCL 1");
    await sleep(500);
    assert.equal(await bb3.queryInt("CURR:PROG?"), 0);
    assert.equal(await bb3.queryStr("SENS:CURR:RANG?"), "BEST");
    assertNear(await bb3.queryFloat("VOLT?"), 7);
    assertNear(await bb3.queryFloat("CURR?"), 2);

    await bb3.write("VOLT:PROG EXT");
    await bb3.write("*RCL 1");
    await sleep(500);
    assert.equal(await bb3.queryInt("VOLT:PROG?"), 0);
    assertNear(await bb3.queryFloat("VOLT?"), 7);
});

test("dcp405+ remote programming: the channel options", options, async bb3 => {
    const options = await bb3.query("SYST:CHAN:OPT? (@101)");
    assert.ok(options.includes('"Rprog"'), options);
    assert.ok(options.includes('"Iprog"'), options);
});
