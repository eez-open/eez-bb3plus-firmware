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

// The IO port: pins 1 to 3 are the inputs DIN1 to DIN3, 4 to 6 the outputs
// DOUT1 to DOUT3 (SYSTem:DIGital), the trigger inputs PIN1 to PIN3 and the
// UART on pins 1 and 4 (SYSTem:COMMunicate:UART). The simulator sets the
// inputs with SIMUlator:PIN<n>, receives with SIMUlator:UART and returns what
// was transmitted with SIMUlator:UART?.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";

const dcp = { 1: "dcp405plus" };

const INPUTS = [1, 2, 3];
const OUTPUTS = [4, 5, 6];

// the functions of each pin; PWM (pin 5) is refused with -241, no driver yet
const INPUT_FUNCTIONS = ["NONE", "DINP", "INH", "SYST", "DLOG"];
const OUTPUT_FUNCTIONS = ["NONE", "DOUT", "FAUL", "ONC", "TOUT"];

test("I/O pins: six pins, 7 is out of range", { slots: dcp }, async bb3 => {
    for (let pin = 1; pin <= 6; pin++) {
        assert.equal(await bb3.query(`SYST:DIG:PIN${pin}:FUNC?`), "NONE");
        assert.equal(await bb3.query(`SYST:DIG:PIN${pin}:POL?`), "POS");
    }
    await bb3.expectError("SYST:DIG:PIN7:FUNC?", -114);
    await bb3.expectError("SYST:DIG:PIN7:POL NEG", -114);
});

test("I/O pins: the functions of the inputs and the outputs", { slots: dcp }, async bb3 => {
    try {
        for (const pin of INPUTS) {
            for (const fn of INPUT_FUNCTIONS) {
                await bb3.write(`SYST:DIG:PIN${pin}:FUNC ${fn}`);
                assert.equal(await bb3.query(`SYST:DIG:PIN${pin}:FUNC?`), fn);
            }
            for (const fn of ["DOUT", "FAUL", "ONC", "TOUT", "PWM"]) {
                await bb3.expectError(`SYST:DIG:PIN${pin}:FUNC ${fn}`, -224);
            }
            await bb3.write(`SYST:DIG:PIN${pin}:FUNC NONE`);
        }
        for (const pin of OUTPUTS) {
            for (const fn of OUTPUT_FUNCTIONS) {
                await bb3.write(`SYST:DIG:PIN${pin}:FUNC ${fn}`);
                assert.equal(await bb3.query(`SYST:DIG:PIN${pin}:FUNC?`), fn);
            }
            for (const fn of ["DINP", "INH", "SYST", "DLOG"]) {
                await bb3.expectError(`SYST:DIG:PIN${pin}:FUNC ${fn}`, -224);
            }
            await bb3.write(`SYST:DIG:PIN${pin}:FUNC NONE`);
        }
        // UART only on pins 1 and 4, PWM only on pin 5 (refused: no driver)
        for (const pin of [2, 3, 5, 6]) {
            await bb3.expectError(`SYST:DIG:PIN${pin}:FUNC UART`, -224);
        }
        await bb3.expectError("SYST:DIG:PIN5:FUNC PWM", -241);
        await bb3.expectError("SYST:DIG:PIN4:FUNC PWM", -224);
    } finally {
        await bb3.write("*RST");
    }
});

test("I/O pins: the inputs with their polarity", { slots: dcp, simOnly: true }, async bb3 => {
    try {
        for (const pin of INPUTS) {
            await bb3.write(`SYST:DIG:PIN${pin}:FUNC DINP`);
            await bb3.write(`SIMU:PIN${pin} ON`);
            assert.equal(await bb3.queryInt(`SIMU:PIN${pin}?`), 1);
            assert.equal(await bb3.queryInt(`SYST:DIG:INP:DATA? ${pin}`), 1);
            await bb3.write(`SYST:DIG:PIN${pin}:POL NEG`);
            assert.equal(await bb3.queryInt(`SYST:DIG:INP:DATA? ${pin}`), 0);
            await bb3.write(`SIMU:PIN${pin} OFF`);
            assert.equal(await bb3.queryInt(`SYST:DIG:INP:DATA? ${pin}`), 1);
        }
        // the outputs are not inputs
        await bb3.expectError("SYST:DIG:INP:DATA? 4", -224);
    } finally {
        await bb3.write("*RST");
    }
});

test("I/O pins: the outputs", { slots: dcp }, async bb3 => {
    try {
        for (const pin of OUTPUTS) {
            await bb3.expectError(`SYST:DIG:OUTP:DATA ${pin},ON`, 315);
            await bb3.write(`SYST:DIG:PIN${pin}:FUNC DOUT`);
            await bb3.write(`SYST:DIG:OUTP:DATA ${pin},ON`);
            assert.equal(await bb3.queryInt(`SYST:DIG:OUTP:DATA? ${pin}`), 1);
            await bb3.write(`SYST:DIG:OUTP:DATA ${pin},OFF`);
            assert.equal(await bb3.queryInt(`SYST:DIG:OUTP:DATA? ${pin}`), 0);
        }
        // the inputs are not outputs
        await bb3.expectError("SYST:DIG:OUTP:DATA 3,ON", -224);
        await bb3.expectError("SYST:DIG:OUTP:DATA? 1", -224);
    } finally {
        await bb3.write("*RST");
    }
});

test("I/O pins: an INHibit input inhibits the outputs", { slots: dcp, simOnly: true }, async bb3 => {
    try {
        await bb3.write("SYST:DIG:PIN3:FUNC INH");
        assert.equal(await bb3.queryInt("SYST:INH?"), 0);
        await bb3.write("SIMU:PIN3 ON");
        await sleep(200);
        assert.equal(await bb3.queryInt("SYST:INH?"), 1);
        await bb3.write("SIMU:PIN3 OFF");
        await sleep(200);
        assert.equal(await bb3.queryInt("SYST:INH?"), 0);
    } finally {
        await bb3.write("SIMU:PIN3 OFF");
        await bb3.write("*RST");
    }
});

test("I/O pins: SYSTrig and DLOGtrig on one input at most, the trigger sources follow", { slots: dcp }, async bb3 => {
    try {
        await bb3.write("TRIG:SOUR PIN3");
        assert.equal(await bb3.query("SYST:DIG:PIN3:FUNC?"), "SYST");

        // another input takes the function
        await bb3.write("SYST:DIG:PIN1:FUNC SYST");
        assert.equal(await bb3.query("TRIG:SOUR?"), "PIN1");
        assert.equal(await bb3.query("SYST:DIG:PIN3:FUNC?"), "NONE");

        await bb3.write("TRIG:DLOG:SOUR PIN2");
        assert.equal(await bb3.query("SYST:DIG:PIN2:FUNC?"), "DLOG");
        await bb3.write("SYST:DIG:PIN3:FUNC DLOG");
        assert.equal(await bb3.query("TRIG:DLOG:SOUR?"), "PIN3");
        assert.equal(await bb3.query("SYST:DIG:PIN2:FUNC?"), "NONE");

        // a source that isn't a pin frees the input
        await bb3.write("TRIG:SOUR BUS");
        assert.equal(await bb3.query("SYST:DIG:PIN1:FUNC?"), "NONE");
        // an input with another function frees the source
        await bb3.write("SYST:DIG:PIN3:FUNC DINP");
        assert.equal(await bb3.query("TRIG:DLOG:SOUR?"), "IMM");
    } finally {
        await bb3.write("*RST");
    }
});

test("I/O pins: a rising edge on DIN3 triggers", { slots: dcp, simOnly: true }, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("LIST:VOLT 1,2");
    await bb3.write("LIST:CURR 0.1");
    await bb3.write("LIST:DWEL 10");
    await bb3.write("VOLT:MODE LIST");
    await bb3.write("CURR:MODE LIST");
    await bb3.write("TRIG:SOUR PIN3");
    try {
        await bb3.write("INIT");
        await bb3.write("SIMU:PIN3 ON");
        await sleep(300);
        // triggered and executing: not initiated any more
        await bb3.expectError("TRIG", -211);
    } finally {
        await bb3.write("ABOR");
        await bb3.write("SIMU:PIN3 OFF");
        await bb3.write("*RST");
    }
});

test("I/O pins: the functions are saved in the profile", { slots: dcp }, async bb3 => {
    try {
        await bb3.write("SYST:DIG:PIN3:FUNC INH");
        await bb3.write("SYST:DIG:PIN6:FUNC DOUT");
        await bb3.write("SYST:DIG:PIN6:POL NEG");
        await bb3.write("*SAV 9");
        await bb3.write("*RST");
        assert.equal(await bb3.query("SYST:DIG:PIN6:FUNC?"), "NONE");
        await bb3.write("*RCL 9");
        assert.equal(await bb3.query("SYST:DIG:PIN3:FUNC?"), "INH");
        assert.equal(await bb3.query("SYST:DIG:PIN6:FUNC?"), "DOUT");
        assert.equal(await bb3.query("SYST:DIG:PIN6:POL?"), "NEG");
    } finally {
        await bb3.write("*RST");
        await bb3.write("MEM:STAT:DEL 9");
    }
});

test("UART: pins 1 and 4 together, settings", { slots: dcp }, async bb3 => {
    try {
        await bb3.write("SYST:DIG:PIN1:FUNC UART");
        assert.equal(await bb3.query("SYST:DIG:PIN4:FUNC?"), "UART");
        await bb3.write("SYST:DIG:PIN4:FUNC DOUT");
        assert.equal(await bb3.query("SYST:DIG:PIN1:FUNC?"), "NONE");
        await bb3.write("SYST:DIG:PIN4:FUNC UART");
        assert.equal(await bb3.query("SYST:DIG:PIN1:FUNC?"), "UART");

        assert.equal(await bb3.queryInt("SYST:COMM:UART:BAUD?"), 9600);
        for (const baud of [9600, 14400, 19200, 38400]) {
            await bb3.write(`SYST:COMM:UART:BAUD ${baud}`);
            assert.equal(await bb3.queryInt("SYST:COMM:UART:BAUD?"), baud);
        }
        // bit-banged: not faster than 38400
        await bb3.expectError("SYST:COMM:UART:BAUD 57600", -222);
        await bb3.expectError("SYST:COMM:UART:BAUD 115200", -222);

        await bb3.write("SYST:COMM:UART:PARI NON");
        assert.equal(await bb3.query("SYST:COMM:UART:PARI?"), "NON");
        await bb3.write("SYST:COMM:UART:DATA 7");
        assert.equal(await bb3.queryInt("SYST:COMM:UART:DATA?"), 7);
        await bb3.write("SYST:COMM:UART:STOP 2");
        assert.equal(await bb3.queryInt("SYST:COMM:UART:STOP?"), 2);
    } finally {
        await bb3.write("SYST:COMM:UART:BAUD 9600");
        await bb3.write("SYST:COMM:UART:PARI EVEN");
        await bb3.write("SYST:COMM:UART:DATA 8");
        await bb3.write("SYST:COMM:UART:STOP 1");
        await bb3.write("*RST");
    }
});

test("UART: transmit and receive in the BUFFer mode", { slots: dcp, simOnly: true }, async bb3 => {
    // the UART is off: nothing to send, the received text is dropped
    await bb3.expectError('SYST:COMM:UART:TRAN "x"', -200);
    await bb3.expectError("SYST:COMM:UART:REC?", -200);
    await bb3.write('SIMU:UART "lost"');

    await bb3.write("SYST:DIG:PIN1:FUNC UART");
    await bb3.write("SYST:COMM:UART:MODE BUFF");
    try {
        assert.equal(await bb3.query("SYST:COMM:UART:REC?"), '""');
        await bb3.write('SIMU:UART "hello"');
        assert.equal(await bb3.query("SYST:COMM:UART:REC?"), '"hello"');
        assert.equal(await bb3.query("SYST:COMM:UART:REC?"), '""');

        await bb3.write('SYST:COMM:UART:TRAN "BB3+"');
        assert.equal((await bb3.queryBlock("SIMU:UART?")).toString("latin1"), "BB3+\n");
        assert.equal((await bb3.queryBlock("SIMU:UART?")).length, 0);
    } finally {
        await bb3.write("*RST");
    }
});

test("UART: the SCPI mode replies over the UART", { slots: dcp, simOnly: true }, async bb3 => {
    await bb3.write("SYST:DIG:PIN1:FUNC UART");
    await bb3.write("SYST:COMM:UART:MODE SCPI");
    try {
        // TRANsmit and RECeive? are for the BUFFer mode
        await bb3.expectError('SYST:COMM:UART:TRAN "x"', -200);
        await bb3.write('SIMU:UART "*IDN?\n"');
        let reply = "";
        for (let i = 0; i < 20 && !reply.endsWith("\n"); i++) {
            await sleep(100);
            reply += (await bb3.queryBlock("SIMU:UART?")).toString("latin1");
        }
        assert.match(reply, /^Envox,/);
    } finally {
        await bb3.write("SYST:COMM:UART:MODE BUFF");
        await bb3.write("*RST");
    }
});
