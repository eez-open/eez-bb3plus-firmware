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

// The firmware update over SCPI (SYSTem:UPDate, SYSTem:DEVeloper), the check of
// the description in the firmware files, and bb3-flash.mjs of
// eez-bb3plus-module-interface. The simulator's upload only goes through the
// steps (platform/simulator/firmware_upload.cpp).

import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { REPO_ROOT, Scpi, assertNear, test } from "../lib/bb3test.mjs";

const BB3_FLASH = path.join(REPO_ROOT, "eez-bb3plus-module-interface", "tools", "bb3-flash.mjs");

const UPDATE_TIMEOUT_MS = 30000;

// BB3_FIRMWARE_INFO_MAGIC and bb3_firmware_info_t of bb3-module.h
const MAGIC = [0x42, 0x42, 0x33, 0x2b, 0x46, 0x57, 0x49, 0x4e, 0x46, 0x4f, 0xe7, 0x2c, 0x91, 0x5a, 0x0d, 0x01];
const INFO_SIZE = 108;
const TARGET_MODULE = 1;
const TARGET_SYSMCU = 2;

const DCP405PLUS = { target: TARGET_MODULE, type: 0x999a, name: "DCP405+" };
const MIO168PLUS = { target: TARGET_MODULE, type: 0x9999, name: "MIO168+" };
const SYSMCU = { target: TARGET_SYSMCU, type: 0xffff, revision: 0xffff, version: 0x0003, metadata: 0, name: "SYSMCU" };

function firmwareInfo({ target, type, revision = 1, version = 0x0102, metadata = 1, name, brand = "Envox", build = "abc1234" }) {
    const info = Buffer.alloc(INFO_SIZE);
    Buffer.from(MAGIC).copy(info);
    info.writeUInt16LE(INFO_SIZE, 16);
    info[18] = target;
    info.writeUInt16LE(type, 20);
    info.writeUInt16LE(revision, 22);
    info.writeUInt16LE(version, 24);
    info.writeUInt16LE(metadata, 26);
    info.write(name, 28);
    info.write(brand, 52);
    info.write(build, 76);
    return info;
}

// A file with the vector table of an application (checked in system_update.cpp)
// and the description. The content has all byte values, also new lines, for the
// transfer over SCPI.
function moduleFile(info) {
    const data = Buffer.from(Array.from({ length: 6000 }, (_, i) => i & 0xff));
    data.writeUInt32LE(0x20010000, 0);
    data.writeUInt32LE(0x08000201, 4);
    if (info) {
        firmwareInfo(info).copy(data, 1002);
    }
    return data;
}

function sysmcuFile(info) {
    const data = Buffer.alloc(2048, 0x5a);
    data.writeUInt32LE(0x20009000, 0);
    data.writeUInt32LE(0x080008c1, 4);
    if (info) {
        firmwareInfo(info).copy(data, 512);
    }
    return data;
}

function hexFile(data, address) {
    const record = (type, offset, bytes) => {
        const raw = Buffer.concat([Buffer.from([bytes.length, (offset >> 8) & 0xff, offset & 0xff, type]), bytes]);
        const sum = raw.reduce((a, b) => a + b, 0);
        return ":" + raw.toString("hex").toUpperCase() + ((-sum) & 0xff).toString(16).toUpperCase().padStart(2, "0");
    };
    const lines = [record(4, 0, Buffer.from([(address >>> 24) & 0xff, (address >>> 16) & 0xff]))];
    for (let pos = 0; pos < data.length; pos += 16) {
        lines.push(record(0, (address & 0xffff) + pos, data.subarray(pos, pos + 16)));
    }
    lines.push(record(1, 0, Buffer.alloc(0)));
    return lines.join("\n") + "\n";
}

function writeUpdates(stateDir) {
    const updates = path.join(stateDir, "storage", "Updates");
    fs.mkdirSync(updates, { recursive: true });
    const write = (name, data) => fs.writeFileSync(path.join(updates, name), data);
    write("dcp.bin", moduleFile(DCP405PLUS));
    write("dcp.hex", hexFile(moduleFile(DCP405PLUS), 0x08000000));
    write("dcp-other-layout.bin", moduleFile({ ...DCP405PLUS, metadata: 200 }));
    write("mio.bin", moduleFile(MIO168PLUS));
    write("unknown.bin", moduleFile(null));
    write("sysmcu.bin", sysmcuFile(SYSMCU));
    // SYSMCU code that says it is a module, and the other way round
    write("sysmcu-as-module.bin", sysmcuFile(DCP405PLUS));
    write("module-as-sysmcu.bin", moduleFile(SYSMCU));
    write("not-a-firmware.txt", "text");
}

const options = { slots: { 1: "dcp405plus" }, simOnly: true, beforeStart: writeUpdates };

async function state(bb3) {
    const answer = await bb3.query("SYST:UPD:STAT?");
    const match = /^(\w+), ?(-?\d+), ?"((?:[^"]|"")*)", ?(\w+)$/.exec(answer);
    assert.ok(match, answer);
    return { state: match[1], progress: parseInt(match[2]), text: match[3], action: match[4] };
}

// Waits until the update ends.
async function result(bb3) {
    const deadline = Date.now() + UPDATE_TIMEOUT_MS;
    for (;;) {
        const status = await state(bb3);
        if (status.state !== "RUNN") {
            return status;
        }
        assert.ok(Date.now() < deadline, "the update doesn't end");
        await sleep(100);
    }
}

// Starts an update that is refused, returns the reason.
async function refused(bb3, command) {
    await bb3.write(command);
    const status = await result(bb3);
    assert.equal(status.state, "FAIL", status.text);
    return status.text;
}

test("SYST:UPD:INF? describes firmware files", options, async bb3 => {
    const dcp = 'MOD,"DCP405+","Envox",39322,1,"1.2",1,"abc1234"';
    const info = async file => (await bb3.query(`SYST:UPD:INF? "/Updates/${file}"`)).replace(/, /g, ",");
    assert.equal(await info("dcp.bin"), dcp);
    assert.equal(await info("dcp.hex"), dcp);
    assert.equal(await info("sysmcu.bin"), 'SYSM,"SYSMCU","Envox",65535,65535,"0.3",0,"abc1234"');
    assert.equal(await info("unknown.bin"), "NONE");
    await bb3.expectError('SYST:UPD:INF? "/Updates/none.bin"', 310);
    await bb3.expectError('SYST:UPD:INF? "/Updates/not-a-firmware.txt"', -224);
});

test("SYST:DEV: off by default, the updates need it", options, async bb3 => {
    assert.equal(await bb3.query("SYST:DEV?"), "0");
    await bb3.expectError('SYST:UPD:MOD 1,"/Updates/dcp.bin"', -203);
    await bb3.expectError('SYST:UPD:SYSM "/Updates/sysmcu.bin"', -203);
    assert.equal((await state(bb3)).state, "IDLE");

    await bb3.write("SYST:DEV ON");
    assert.equal(await bb3.query("SYST:DEV?"), "1");
    await bb3.expectError('SYST:UPD:MOD 1,"/Updates/none.bin"', 310);
    await bb3.expectError('SYST:UPD:MOD 6,"/Updates/dcp.bin"', -222);
    assert.equal((await state(bb3)).state, "IDLE");

    await bb3.write("SYST:DEV OFF");
    assert.equal(await bb3.query("SYST:DEV?"), "0");
});

test("SYST:UPD:MOD: the module is updated and works again", options, async bb3 => {
    await bb3.write("SYST:DEV ON");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 3.3");
    await bb3.write("OUTP ON");

    await bb3.write('SYST:UPD:MOD 1,"/Updates/dcp.bin"');
    assert.equal((await state(bb3)).state, "RUNN");
    await bb3.expectError('SYST:UPD:MOD 1,"/Updates/dcp.bin"', -200);

    const status = await result(bb3);
    assert.deepEqual([status.state, status.action], ["SUCC", "NONE"], status.text);

    const deadline = Date.now() + UPDATE_TIMEOUT_MS;
    let outp = null;
    while (outp === null) {
        outp = await bb3.queryInt("OUTP?").catch(() => null);
        assert.ok(Date.now() < deadline, "the module doesn't answer");
        await sleep(100);
    }
    await bb3.errors();
    assert.equal(outp, 0);
    await bb3.write("VOLT 1.5");
    assertNear(await bb3.queryFloat("VOLT?"), 1.5);
    assert.deepEqual(await bb3.errors(), []);

    // a second one after the first has ended
    await bb3.write('SYST:UPD:MOD 1,"/Updates/unknown.bin"');
    assert.equal((await result(bb3)).state, "SUCC");
});

test("SYST:UPD: the firmware must fit the target", options, async bb3 => {
    await bb3.write("SYST:DEV ON");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 3.3");

    // also in the developer mode
    assert.match(await refused(bb3, 'SYST:UPD:SYSM "/Updates/dcp.bin"'), /DCP405\+, not of SYSMCU/);
    assert.match(await refused(bb3, 'SYST:UPD:SYSM "/Updates/sysmcu-as-module.bin"'), /DCP405\+, not of SYSMCU/);
    assert.match(await refused(bb3, 'SYST:UPD:MOD 1,"/Updates/sysmcu.bin"'), /SYSMCU, not of a module/);
    assert.match(await refused(bb3, 'SYST:UPD:MOD 1,"/Updates/module-as-sysmcu.bin"'), /SYSMCU, not of a module/);

    // nothing is stopped
    assertNear(await bb3.queryFloat("VOLT?"), 3.3);

    // another module and another layout: allowed in the developer mode
    await bb3.write('SYST:UPD:MOD 1,"/Updates/mio.bin"');
    assert.equal((await result(bb3)).state, "SUCC");
    await bb3.write('SYST:UPD:MOD 1,"/Updates/dcp-other-layout.bin"');
    assert.equal((await result(bb3)).state, "SUCC");
});

test("SYST:UPD:MOD: an empty slot", options, async bb3 => {
    await bb3.write("SYST:DEV ON");
    await bb3.write('SYST:UPD:MOD 3,"/Updates/mio.bin"');
    const status = await result(bb3);
    // BB3+ finds the module at the boot
    assert.deepEqual([status.state, status.action], ["SUCC", "REST"], status.text);
});

test("SYST:UPD:SYSM: SYSMCU installs the firmware at the power up", options, async bb3 => {
    await bb3.write("SYST:DEV ON");
    await bb3.write('SYST:UPD:SYSM "/Updates/sysmcu.bin"');
    const status = await result(bb3);
    assert.deepEqual([status.state, status.action], ["SUCC", "SHUT"], status.text);
});

// bb3-flash.mjs: { code, out }
function flash(bb3, args) {
    return new Promise(resolve => {
        const child = spawn(process.execPath, [BB3_FLASH, "--host", bb3.host, "--port", String(bb3.port), ...args]);
        let out = "";
        child.stdout.on("data", data => (out += data));
        child.stderr.on("data", data => (out += data));
        child.on("close", code => resolve({ code, out }));
    });
}

test("bb3-flash.mjs", options, async bb3 => {
    const dir = fs.mkdtempSync(path.join(bb3.sim.runDir, "flash-"));
    const file = path.join(dir, "my module.bin");
    fs.writeFileSync(file, moduleFile(DCP405PLUS));
    // BB3+ has one SCPI connection
    bb3.close();
    await sleep(500);

    let r = await flash(bb3, ["--info", "1", file]);
    assert.equal(r.code, 0, r.out);
    assert.match(r.out, /Envox DCP405\+ 1\.2 \(abc1234\), module type 0x999A, revision 0x0001/);

    r = await flash(bb3, ["1", file]);
    assert.equal(r.code, 1, r.out);
    assert.match(r.out, /developer mode of BB3\+ is off/);

    r = await flash(bb3, ["--developer-mode", "1", file]);
    assert.equal(r.code, 0, r.out);
    assert.match(r.out, /The firmware is uploaded\./);
    assert.match(r.out, /Slot 1: DCP405\+/);

    // the same file again, the developer mode is on now
    r = await flash(bb3, ["1", file]);
    assert.equal(r.code, 0, r.out);

    const sysmcu = path.join(dir, "sysmcu.bin");
    fs.writeFileSync(sysmcu, sysmcuFile(SYSMCU));
    r = await flash(bb3, ["1", sysmcu]);
    assert.equal(r.code, 1, r.out);
    assert.match(r.out, /SYSMCU, not of a module/);

    // the file came over unchanged
    const own = await Scpi.connect(bb3.host, bb3.port);
    try {
        const block = await own.queryBlock('MMEM:UPL? "/Updates/my_module.bin"');
        assert.ok(block.equals(moduleFile(DCP405PLUS)));
    } finally {
        own.close();
    }
});
