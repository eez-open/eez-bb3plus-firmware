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

// The firmware of the modules and BB3+: the check of the interface number (the
// layout of the assets), the firmware files of BB3+ (firmware_list.h) and the
// safe mode.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { Simulator, assertNear, config, newRunDir, test } from "../lib/bb3test.mjs";
import { DCP405PLUS, DCP405PLUS_H523, DEMO_PSU, METADATA_VERSION, MIO168PLUS, SYSMCU, makeLibraryIncompatible, moduleFile, setLibraryRevision, sysmcuFile } from "../lib/firmware.mjs";
import { copySimulator } from "../lib/simulator.mjs";

const UPDATE_TIMEOUT_MS = 30000;

// the folder of the firmware files, for all tests of this file
const FIRMWARE_DIR = path.join(newRunDir({ all: false }), "firmware");
const env = { EEZ_BB3_FIRMWARE_PATH: FIRMWARE_DIR };

function writeFirmware(files) {
    fs.rmSync(FIRMWARE_DIR, { recursive: true, force: true });
    for (const [name, data] of Object.entries(files)) {
        fs.mkdirSync(path.dirname(path.join(FIRMWARE_DIR, name)), { recursive: true });
        fs.writeFileSync(path.join(FIRMWARE_DIR, name), data);
    }
}

const withFiles = files => () => writeFirmware(files);

// the answer of SYST:UPD:MOD? and SYST:UPD:SYSM?
async function info(bb3, query) {
    const items = [...(await bb3.query(query)).matchAll(/(?:^|,)\s*(?:"((?:[^"]|"")*)"|([^,]*))/g)].map(m => m[1] ?? m[2].trim());
    const [state, name, version, build, ...rest] = items;
    const files = [];
    for (let i = 0; i < rest.length; i += 3) {
        files.push(rest.slice(i, i + 3));
    }
    return { state, name, version, build, files };
}

// Waits until the update ends: [state, text, action].
async function result(bb3) {
    const deadline = Date.now() + UPDATE_TIMEOUT_MS;
    for (;;) {
        const [, state, , text, action] = /^(\w+), ?(-?\d+), ?"((?:[^"]|"")*)", ?(\w+)$/.exec(await bb3.query("SYST:UPD:STAT?"));
        if (state !== "RUNN") {
            return { state, text, action };
        }
        assert.ok(Date.now() < deadline, "the update doesn't end");
        await sleep(100);
    }
}

const incompatibleDemoPsu = dir => makeLibraryIncompatible(dir, "demo-psu");

for (const garbage of [false, true]) test(
    `a module with another layout of the assets is not started${garbage ? ", the assets are garbage" : ""}`,
    {
        slots: { 1: "demo-psu", 2: "dcp405plus" }, simOnly: true, env, beforeStart: withFiles({}),
        changeSimulator: dir => makeLibraryIncompatible(dir, "demo-psu", { garbage })
    },
    async bb3 => {
        const demo = await info(bb3, "SYST:UPD:MOD? 1");
        assert.deepEqual([demo.state, demo.name, demo.version, demo.files], ["NEED", "Demo PSU", "0.1", []]);
        assert.notEqual(demo.build, "");
        assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 1"), "Demo PSU");

        // the other module works, it is the first power channel
        assert.equal((await info(bb3, "SYST:UPD:MOD? 2")).state, "NFIL");
        assert.equal(await bb3.queryInt("SYST:CHAN:COUN?"), 1);
        await bb3.write("INST:SEL CH1");
        await bb3.write("VOLT 2.5");
        assertNear(await bb3.queryFloat("VOLT?"), 2.5);
        assert.equal((await info(bb3, "SYST:UPD:MOD? 3")).state, "EMPT");
        assert.deepEqual(await bb3.errors(), []);
    }
);

// The description of the firmware comes, the assets don't (the second frame of
// every assets request is lost, module-bridge-local.cpp): the description alone
// tells that the module needs an update, also when BB3+ can't read its assets.
test(
    "a module with another layout of the assets is not started, the assets don't arrive",
    {
        slots: { 1: "demo-psu", 2: "dcp405plus" }, simOnly: true, beforeStart: withFiles({}),
        env: { ...env, EEZ_BB3_SIM_ASSETS_LOST: "1:1" }, changeSimulator: incompatibleDemoPsu
    },
    async bb3 => {
        const demo = await info(bb3, "SYST:UPD:MOD? 1");
        assert.deepEqual([demo.state, demo.name], ["NEED", "Demo PSU"]);
        assert.equal(await bb3.queryInt("SYST:CHAN:COUN?"), 1);
        // "Update needed", not a failed start: no Resync
        await bb3.expectError("DEBU:MOD:RESY 1", -241);
        assert.deepEqual(await bb3.errors(), []);
    }
);

test(
    "a module with another layout can be updated",
    {
        slots: { 1: "demo-psu" }, simOnly: true, env, changeSimulator: incompatibleDemoPsu,
        beforeStart: withFiles({
            "demo/new.bin": moduleFile({ ...DEMO_PSU, version: 0x0003 }),
            "demo/old-layout.bin": moduleFile({ ...DEMO_PSU, version: 0x0009, metadata: METADATA_VERSION + 1 }),
        })
    },
    async bb3 => {
        const demo = await info(bb3, "SYST:UPD:MOD? 1");
        assert.deepEqual([demo.state, demo.files], ["NEED", [["Demo PSU", "0.3", "abc1234"]]]);

        await bb3.write("SYST:DEV ON");
        await bb3.write("SYST:UPD:MOD 1");
        // the simulator doesn't write the firmware
        const status = await result(bb3);
        assert.equal(status.state, "FAIL");
        assert.match(status.text, /uploaded, but it is for another version of BB3\+/);
    }
);

// Profile 0 (auto recall) keeps the settings of the module that is not started.
test("profile 0 is not saved while a module needs an update", { simOnly: true, skip: config.target === "hw" }, async (_, t) => {
    const runDir = path.join(newRunDir({ all: false }), "profile0");
    const exe = copySimulator(config.simDir, path.join(runDir, "bin"));
    const badExe = copySimulator(config.simDir, path.join(runDir, "bad"));
    makeLibraryIncompatible(path.dirname(badExe), "demo-psu");

    const slots = { 1: "demo-psu", 2: "dcp405plus" };
    const beforeStart = stateDir => {
        const file = path.join(stateDir, "storage", "config.txt");
        fs.writeFileSync(file, fs.readFileSync(file, "utf8").replace("autoRecallEnabled=0", "autoRecallEnabled=1"));
    };
    const profile0 = path.join(runDir, "state", "storage", "Profiles", "0.profile");

    async function run(simExe, fn) {
        const sim = new Simulator(simExe, runDir, slots, { show: config.show, beforeStart });
        const scpi = await sim.start();
        try {
            // after the auto recall
            await sleep(4000);
            await fn(scpi);
        } finally {
            await sim.stop(scpi);
            scpi.close();
        }
    }

    await run(exe, async scpi => {
        await scpi.write("INST:SEL CH1");
        await scpi.write("VOLT 4.2");
        await scpi.write("INST:SEL CH2");
        await scpi.write("VOLT 1.1");
    });
    const saved = fs.readFileSync(profile0, "utf8");

    await run(badExe, async scpi => {
        assert.equal((await info(scpi, "SYST:UPD:MOD? 1")).state, "NEED");
        // the DCP405+ is the first power channel now
        await scpi.write("INST:SEL CH1");
        assertNear(await scpi.queryFloat("VOLT?"), 1.1);
        await scpi.write("VOLT 2.2");

        // an update of the other module saves and recalls profile 0
        const updates = path.join(runDir, "state", "storage", "Updates");
        fs.writeFileSync(path.join(updates, "dcp.bin"), moduleFile(DCP405PLUS));
        await scpi.write("SYST:DEV ON");
        await scpi.write('SYST:UPD:MOD 2,"/Updates/dcp.bin"');
        assert.equal((await result(scpi)).state, "SUCC");
        assertNear(await scpi.queryFloat("VOLT?"), 1.1);
    });
    assert.equal(fs.readFileSync(profile0, "utf8"), saved);

    await run(exe, async scpi => {
        await scpi.write("INST:SEL CH1");
        assertNear(await scpi.queryFloat("VOLT?"), 4.2);
    });
});

test(
    "firmware files: the newest one for the module",
    {
        slots: { 1: "dcp405plus", 2: "demo-psu", 3: 4321 }, simOnly: true, env,
        beforeStart: withFiles({
            // newer than the simulated module (its real version, 0.x)
            "dcp405plus/a.bin": moduleFile({ ...DCP405PLUS, version: 0x0102, build: "two" }),
            "dcp405plus/b.bin": moduleFile({ ...DCP405PLUS, version: 0x0105, build: "five" }),
            "dcp405plus/other-revision.bin": moduleFile({ ...DCP405PLUS, revision: 2, version: 0x0109 }),
            "dcp405plus/other-layout.bin": moduleFile({ ...DCP405PLUS, metadata: METADATA_VERSION + 1, version: 0x0109 }),
            "demo.bin": moduleFile({ ...DEMO_PSU, version: 0x0001 }),
            "mio168plus/mio.bin": moduleFile(MIO168PLUS),
            "mio168plus/unknown.bin": moduleFile(null),
            "mio168plus/readme.txt": "text",
            "sysmcu/sysmcu.bin": sysmcuFile(SYSMCU),
            "too/deep/sysmcu.bin": sysmcuFile({ ...SYSMCU, version: 0x0909 }),
        })
    },
    async bb3 => {
        const dcp = await info(bb3, "SYST:UPD:MOD? 1");
        const version = JSON.parse(await bb3.query("SYST:SLOT:FIRM? 1"));
        assert.match(version, /^0\.\d+$/);
        assert.deepEqual([dcp.state, dcp.name, dcp.version], ["AVA", "DCP405+", version]);
        assert.deepEqual(dcp.files, [["DCP405+", "1.5", "five"], ["DCP405+", "1.2", "two"]]);

        // a module BB3+ knows nothing about
        const demo = await info(bb3, "SYST:UPD:MOD? 2");
        assert.deepEqual([demo.state, demo.name, demo.files], ["CURR", "Demo PSU", [["Demo PSU", "0.1", "abc1234"]]]);

        // no firmware: the files of all modules
        const none = await info(bb3, "SYST:UPD:MOD? 3");
        assert.deepEqual([none.state, none.name, none.version], ["NFIR", "", ""]);
        assert.deepEqual(none.files.map(file => file[0] + " " + file[1]), ["DCP405+ 1.9", "DCP405+ 1.5", "DCP405+ 1.2", "Demo PSU 0.1", "MIO168+ 1.2"]);

        // the simulator has no SYSMCU version
        const sysmcu = await info(bb3, "SYST:UPD:SYSM?");
        assert.deepEqual([sysmcu.state, sysmcu.files], ["AVA", [["SYSMCU", "0.3", "abc1234"]]]);

        await bb3.write("SYST:DEV ON");
        // which one it should be isn't known
        await bb3.expectError("SYST:UPD:MOD 3", 310);
        await bb3.expectError("SYST:UPD:MOD 4", 310);
        await bb3.write("SYST:UPD:MOD 1");
        assert.equal((await result(bb3)).state, "SUCC");
    }
);

// The DCP405+ r4B5 has another MCU than the boards before it: its firmware is another
// image, with the same module type and version.
const dcp405plusFiles = withFiles({
    "dcp405plus/dcp405plus-1.2.bin": moduleFile({ ...DCP405PLUS, mcu: 0x474, build: "h503" }),
    "dcp405plus-h523/dcp405plus-h523-1.2.bin": moduleFile({ ...DCP405PLUS_H523, build: "h523" }),
});

for (const [board, revision, build] of [["R0B1", 0x0001, "h503"], ["R4B5", 0x0405, "h523"]]) test(
    `firmware files: the one for the hardware revision ${board} of the module`,
    {
        slots: { 1: "dcp405plus", 3: 4321 }, simOnly: true, env, beforeStart: dcp405plusFiles,
        changeSimulator: dir => setLibraryRevision(dir, "dcp405plus", revision)
    },
    async bb3 => {
        assert.equal(await bb3.queryStr("SYST:SLOT:VERS? 1"), board);
        const dcp = await info(bb3, "SYST:UPD:MOD? 1");
        assert.deepEqual([dcp.state, dcp.files], ["AVA", [["DCP405+", "1.2", build]]]);

        // no firmware: both
        const none = await info(bb3, "SYST:UPD:MOD? 3");
        assert.deepEqual(none.files.map(file => file[2]), ["h503", "h523"]);
        assert.deepEqual(await bb3.errors(), []);
    }
);

const safeModeOptions = {
    slots: { 1: "dcp405plus" }, simOnly: true, env, args: ["--safe-mode"],
    beforeStart: stateDir => {
        writeFirmware({ "dcp.bin": moduleFile({ ...DCP405PLUS, version: 0x0102 }) });
        const storage = path.join(stateDir, "storage");
        const file = path.join(storage, "config.txt");
        fs.writeFileSync(file, fs.readFileSync(file, "utf8").replace("autoRecallEnabled=0", "autoRecallEnabled=1"));
        fs.mkdirSync(path.join(storage, "Profiles"), { recursive: true });
        fs.writeFileSync(path.join(storage, "Profiles", "0.profile"), "not changed");
    }
};

test("safe mode: the modules are not started, but can be updated", safeModeOptions, async bb3 => {
    assert.equal(await bb3.query("SYST:SAF?"), "1");
    assert.equal(await bb3.queryInt("SYST:CHAN:COUN?"), 0);
    const dcp = await info(bb3, "SYST:UPD:MOD? 1");
    assert.deepEqual([dcp.state, dcp.name, dcp.files.length], ["AVA", "DCP405+", 1]);

    await bb3.write("SYST:DEV ON");
    await bb3.write("SYST:UPD:MOD 1");
    const status = await result(bb3);
    assert.deepEqual([status.state, status.action], ["SUCC", "REST"], status.text);
    assert.match(status.text, /leave the safe mode/);

    const profile0 = path.join(bb3.sim.stateDir, "storage", "Profiles", "0.profile");
    await sleep(3000);
    assert.equal(fs.readFileSync(profile0, "utf8"), "not changed");
});

test("not in the safe mode", { slots: {}, simOnly: true }, async bb3 => {
    assert.equal(await bb3.query("SYST:SAF?"), "0");
});
