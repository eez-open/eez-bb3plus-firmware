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

// The common commands and the status of BB3+ (*RST, *OPC, *TST?,
// STATus:PRESet), the trigger, the lists, the data logging, the profiles, the
// file download and DIAGnostic:TEST?.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";

const dcp = { 1: "dcp405plus" };

const ESR_OPC = 1;

// Sends a query without the *OPC? of the client and reads its answer: the
// "**ERROR" lines before it are returned too.
async function rawQuery(bb3, command) {
    bb3._send(command + "\n");
    const errorLines = [];
    for (;;) {
        const line = await bb3._readLine();
        if (line.startsWith("**ERROR")) {
            errorLines.push(line);
        } else if (!line.startsWith("**")) {
            return { answer: line, errorLines };
        }
    }
}

test("*RST doesn't change the status registers and the error queue", { slots: dcp }, async bb3 => {
    await bb3.write("*ESE 36");
    await bb3.write("*SRE 8");
    await bb3.write("STAT:QUES:ENAB 16");
    await bb3.write("STAT:OPER:ENAB 1024");
    await assert.rejects(bb3.write("SYST:BOGUS"));
    await bb3.write("*RST");
    assert.equal(await bb3.queryInt("*ESE?"), 36);
    assert.equal(await bb3.queryInt("*SRE?"), 8);
    assert.equal(await bb3.queryInt("STAT:QUES:ENAB?"), 16);
    assert.equal(await bb3.queryInt("STAT:OPER:ENAB?"), 1024);
    assert.deepEqual((await bb3.errors()).map(([code]) => code), [-113]);
    // the settings are reset
    assert.equal(await bb3.query("INST?"), "(@101)");
});

test("STATus:PRESet doesn't change *ESE and *SRE", { slots: dcp }, async bb3 => {
    await bb3.write("*ESE 36");
    await bb3.write("*SRE 8");
    await bb3.write("STAT:QUES:ENAB 16");
    await bb3.write("STAT:OPER:ENAB 1024");
    await bb3.write("STAT:PRES");
    assert.equal(await bb3.queryInt("*ESE?"), 36);
    assert.equal(await bb3.queryInt("*SRE?"), 8);
    assert.equal(await bb3.queryInt("STAT:QUES:ENAB?"), 0);
    assert.equal(await bb3.queryInt("STAT:OPER:ENAB?"), 0);
});

test("*OPC sets the OPC bit when the output is switched on", { slots: dcp }, async bb3 => {
    await bb3.queryInt("*ESR?");
    await bb3.write("VOLT 5");
    // OUTP is applied by the module on the sync after it
    await bb3.write("OUTP ON;*OPC");
    let esr = 0;
    for (let i = 0; i < 50 && !(esr & ESR_OPC); i++) {
        esr = await bb3.queryInt("*ESR?");
        if (!(esr & ESR_OPC)) {
            await sleep(20);
        }
    }
    assert.equal(esr & ESR_OPC, ESR_OPC);
    // *WAI and *OPC? return when the sync is done: the output is on
    await bb3.write("OUTP OFF;*WAI");
    assert.equal(await bb3.queryInt("OUTP?"), 0);
    await bb3.write("OUTP ON");
    assert.equal(await bb3.query("*OPC?;OUTP?"), "1;1");
    await bb3.write("OUTP OFF");
});

test("*CLS cancels *OPC", { slots: dcp }, async bb3 => {
    await bb3.queryInt("*ESR?");
    await bb3.write("*OPC");
    // nothing is pending: the bit is set at once
    assert.equal((await bb3.queryInt("*ESR?")) & ESR_OPC, ESR_OPC);
    await bb3.write("OUTP ON;*OPC;*CLS");
    await sleep(200);
    assert.equal((await bb3.queryInt("*ESR?")) & ESR_OPC, 0);
    await bb3.write("OUTP OFF");
});

test("*TST? passes", { slots: dcp }, async bb3 => {
    const { answer, errorLines } = await rawQuery(bb3, "*TST?");
    assert.equal(answer, "0");
    assert.deepEqual(errorLines, []);
    assert.deepEqual(await bb3.errors(), []);
});

test("*TST? fails with -330 and the errors of the failed tests", {
    slots: dcp,
    simOnly: true,
    // a file in place of a standard folder of the storage: the storage test
    // fails (-250)
    beforeStart: stateDir => fs.writeFileSync(path.join(stateDir, "storage", "Updates"), ""),
}, async bb3 => {
    await bb3.write("*CLS");
    const { answer } = await rawQuery(bb3, "*TST?");
    assert.equal(answer, "1");
    assert.deepEqual((await bb3.errors()).map(([code]) => code), [-330, -250]);
});

test("DIAGnostic:TEST? shows the result 0 as none", { slots: dcp }, async bb3 => {
    const answer = await bb3.query("DIAG:TEST?");
    const entries = answer.split(/","/).map(x => x.replace(/^"|"$/g, ""));
    // one power channel: CH2 is not installed, its result is 0
    assert.ok(entries.includes("0, CH2, not installed, none"), answer);
    assert.ok(entries.includes("2, CH1, installed, passed"), answer);
    assert.equal(await bb3.queryInt("DIAG:TEST? CH2"), 0);
    assert.equal(await bb3.queryInt("DIAG:TEST? SLOT1"), 2);
});

test("INSTrument:SELect? without channels: -241", {}, async bb3 => {
    await bb3.expectError("INST?", -241);
});

test("INSTrument:COUPle:TRACking? unquoted", { slots: dcp }, async bb3 => {
    assert.equal(await bb3.query("INST:COUP:TRAC?"), "NONE");
});

test("LIST:VOLTage and LIST:CURRent take numbers only", { slots: dcp }, async bb3 => {
    await bb3.expectError("LIST:VOLT MIN", -104);
    await bb3.expectError("LIST:VOLT 1,MAX", -104);
    await bb3.expectError("LIST:CURR DEF", -104);
    await bb3.expectError("LIST:DWEL UP", -104);
    await bb3.write("LIST:VOLT 1,2");
    assert.equal(await bb3.query("LIST:VOLT?"), "1,2");
});

// an answer that is left out would also be missed by the client that waits for it
test("queries without a value answer an empty line", { slots: { 1: "dcp405plus", 2: "demo-psu" } }, async bb3 => {
    for (const channel of [1, 2]) {
        await bb3.write(`INST:SEL CH${channel}`);
        for (const list of ["VOLT", "CURR", "DWEL"]) {
            assert.equal(await bb3.query(`LIST:${list}?`), "", `${list} of CH${channel}`);
        }
    }
    assert.equal(await bb3.query("SENS:DLOG:TRAC:X:UNIT?"), "");
    assert.equal(await bb3.query("*OPC?;LIST:VOLT?"), "1;");
    assert.equal(await bb3.query("LIST:VOLT?;*OPC?"), ";1");
});

test("TRIGger:IMMediate triggers whatever the source", { slots: dcp }, async bb3 => {
    await bb3.expectError("TRIG", -211);
    await bb3.write("LIST:VOLT 1,2");
    await bb3.write("LIST:CURR 0.1");
    await bb3.write("LIST:DWEL 10");
    await bb3.write("VOLT:MODE LIST");
    await bb3.write("CURR:MODE LIST");
    await bb3.write("TRIG:SOUR BUS");
    await bb3.write("INIT");
    await bb3.write("TRIG");
    // executing: not initiated any more
    await bb3.expectError("TRIG", -211);
    await bb3.write("ABOR");
});

test("INITiate:DLOG fails at once", { slots: dcp }, async bb3 => {
    // nothing to log
    await bb3.expectError('INIT:DLOG "/a.dlog"', -200);
    await bb3.write('SENS:DLOG:ITEM1 "U",(@101)');
    await bb3.write("TRIG:DLOG:SOUR BUS");
    await bb3.write('INIT:DLOG "/a.dlog"');
    await bb3.expectError('INIT:DLOG "/b.dlog"', 752);
    await bb3.expectError('SENS:DLOG:ITEM2 "I",(@101)', 752);
    await bb3.write("ABOR:DLOG");
    await bb3.write('INIT:DLOG "/b.dlog"');
    await bb3.write("ABOR:DLOG");
});

test("the profile location 10", { slots: dcp }, async bb3 => {
    assert.equal(await bb3.queryInt("MEM:STAT:VAL? 10"), 0);
    await bb3.write("*SAV 10");
    assert.equal(await bb3.queryInt("MEM:STAT:VAL? 10"), 1);
    await bb3.write("*RCL 10");
    await bb3.expectError('MEM:STAT:NAME 10,"x"', -222);
    await bb3.expectError("MEM:STAT:REC:SEL 10", -222);
});

test("MMEMory:DOWNload: ABORt and FNAMe", { slots: {}, simOnly: true }, async bb3 => {
    const storage = path.join(bb3.sim.stateDir, "storage");
    const content = name => fs.readFileSync(path.join(storage, name), "latin1");

    // FNAMe ends the download and sets the name of the next one
    await bb3.write('MMEM:DOWN:FNAM "/a.txt"');
    await bb3.write("MMEM:DOWN:DATA #15hello");
    await bb3.write('MMEM:DOWN:FNAM "/b.txt"');
    await bb3.write("MMEM:DOWN:DATA #15world");
    await bb3.write('MMEM:DOWN:FNAM ""');
    assert.equal(content("a.txt"), "hello");
    assert.equal(content("b.txt"), "world");

    // ABORt before the first block: the file is not touched
    await bb3.write('MMEM:DOWN:FNAM "/a.txt"');
    await bb3.write("MMEM:DOWN:ABOR");
    assert.equal(content("a.txt"), "hello");
    // without a name nothing happens
    await bb3.write('MMEM:DOWN:FNAM ""');
    await bb3.write("MMEM:DOWN:ABOR");

    // ABORt after a block: the file of the download is deleted
    await bb3.write('MMEM:DOWN:FNAM "/c.txt"');
    await bb3.write("MMEM:DOWN:DATA #13abc");
    await bb3.write("MMEM:DOWN:ABOR");
    assert.equal(fs.existsSync(path.join(storage, "c.txt")), false);
    await bb3.expectError("MMEM:DOWN:DATA #13abc", -259);
});

test("MMEMory:CATalog? gives the name, the type, the size and the time of the last change", { slots: {}, simOnly: true }, async bb3 => {
    const storage = path.join(bb3.sim.stateDir, "storage");
    fs.writeFileSync(path.join(storage, "a, b.txt"), "hello");
    fs.mkdirSync(path.join(storage, "Folder"), { recursive: true });

    const entries = [...(await bb3.query('MMEM:CAT? "/"')).matchAll(/"((?:[^"]|"")*)"/g)].map(match =>
        match[1].replaceAll('""', '"')
    );
    const entry = entries.find(entry => entry.startsWith("a, b.txt,"));
    // the name can have commas: the fields after it are taken from the right
    const match = /^a, b\.txt,BIN,5,(\d{4})-(\d\d)-(\d\d)T(\d\d):(\d\d):(\d\d)$/.exec(entry);
    assert.ok(match, entry);
    // the same local time as MMEMory:DATE? and MMEMory:TIME?
    const numbers = text => text.split(",").map(part => parseInt(part));
    assert.deepEqual(numbers(await bb3.query('MMEM:DATE? "/a, b.txt"')), match.slice(1, 4).map(Number));
    assert.deepEqual(numbers(await bb3.query('MMEM:TIME? "/a, b.txt"')), match.slice(4, 7).map(Number));

    assert.ok(
        entries.some(entry => /^Folder,FOLD,0,\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d$/.test(entry)),
        entries.join("\n")
    );
});
