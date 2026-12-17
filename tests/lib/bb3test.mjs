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

// The test function of the system tests, see tests/README.md.
//
//     test(name, { slots, simOnly, ... }, async bb3 => { ... })
//
// bb3 is a SCPI client (Scpi) connected to:
// - the simulator (default): a new simulator for each test, with the modules
//   given by `slots`
// - the real BB3+ (--target hw): the modules in its slots must match `slots`,
//   else the test is skipped
//
// run.mjs passes its options in the environment (BB3_TEST_*); a test file run
// with `node --test` directly uses the defaults.

import { AssertionError } from "node:assert";
import fs from "node:fs";
import net from "node:net";
import os from "node:os";
import path from "node:path";
import { test as nodeTest } from "node:test";
import { setTimeout as sleep } from "node:timers/promises";
import { fileURLToPath } from "node:url";

import { Scpi } from "./scpi.mjs";
import { MODULE_MODELS, Simulator, copySimulator, defaultBuildDir } from "./simulator.mjs";

export { MODULE_MODELS, MODULE_TYPES, Simulator } from "./simulator.mjs";
export { Scpi, ScpiError } from "./scpi.mjs";

export const REPO_ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..", "..");

// the folder of the test runs: a folder per run, the last KEEP_RUNS are kept
export const RUNS_DIR = path.join(os.tmpdir(), "bb3-tests");
const KEEP_RUNS = 3;
// a run folder this young is never removed (another test file may use it)
const MIN_AGE_TO_REMOVE = 60 * 60 * 1000;

const env = process.env;

export const config = {
    target: env.BB3_TEST_TARGET || "sim",
    simDir: env.BB3_TEST_SIM_DIR || defaultBuildDir(REPO_ROOT),
    show: env.BB3_TEST_SHOW === "1",
    hwHost: env.BB3_TEST_HW_HOST || "bb3plus",
    hwPort: parseInt(env.BB3_TEST_HW_PORT || "5025"),
};

// A new folder in RUNS_DIR. Removes the old runs but the last KEEP_RUNS; with
// all = false, only those older than MIN_AGE_TO_REMOVE (test files run with
// `node --test` directly make a run folder each, at the same time).
export function newRunDir({ all = true } = {}) {
    fs.mkdirSync(RUNS_DIR, { recursive: true });
    const old = fs
        .readdirSync(RUNS_DIR)
        .filter(name => name.startsWith("run-"))
        .sort();
    for (const name of old.slice(0, Math.max(0, old.length - (KEEP_RUNS - 1)))) {
        const dir = path.join(RUNS_DIR, name);
        try {
            if (all || Date.now() - fs.statSync(dir).mtimeMs > MIN_AGE_TO_REMOVE) {
                fs.rmSync(dir, { recursive: true, force: true });
            }
        } catch {
            // in use (Windows) or already removed
        }
    }
    const stamp = new Date().toISOString().replace(/[-:]/g, "").replace("T", "-").slice(0, 15);
    const dir = path.join(RUNS_DIR, `run-${stamp}-${process.pid}`);
    fs.mkdirSync(dir, { recursive: true });
    return dir;
}

let runDir = env.BB3_TEST_RUN_DIR || null;
let simulatorExe = env.BB3_TEST_EXE || null;

function getRunDir() {
    if (runDir === null) {
        runDir = newRunDir({ all: false });
    }
    return runDir;
}

// The copied simulator executable: run.mjs copies it once for all test files,
// without run.mjs each test file copies it.
function getSimulatorExe() {
    if (simulatorExe === null) {
        simulatorExe = copySimulator(config.simDir, path.join(getRunDir(), "bin"));
    }
    return simulatorExe;
}

// The own folder of a test in the run folder, from the test file and name.
function testDir(t) {
    const file = t.filePath ? path.basename(t.filePath).replace(/\.test\.mjs$|\.mjs$/, "") : "test";
    const base = `${file}-${t.name}`.replace(/[^A-Za-z0-9_.-]+/g, "_").slice(0, 100);
    let dir = path.join(getRunDir(), base);
    for (let i = 2; fs.existsSync(dir); i++) {
        dir = path.join(getRunDir(), `${base}-${i}`);
    }
    return dir;
}

async function runOnSimulator(t, slots, simOptions, changeSimulator, fn) {
    const dir = testDir(t);
    let exe = getSimulatorExe();
    if (changeSimulator) {
        // an own copy of the simulator
        exe = copySimulator(path.dirname(exe), path.join(dir, "bin"));
        changeSimulator(path.dirname(exe));
    }
    const sim = new Simulator(exe, dir, slots, { show: config.show, ...simOptions });
    let scpi = null;
    let failed = true;
    try {
        scpi = await sim.start();
        scpi.sim = sim;
        await fn(scpi, t);
        failed = false;
    } finally {
        await sim.stop(scpi);
        if (scpi) {
            scpi.close();
        }
        if (failed) {
            t.diagnostic(`simulator run folder: ${dir}`);
            t.diagnostic(`simulator.log (end):\n${sim.logTail()}`);
        }
    }
}

async function runOnHardware(t, slots, fn) {
    const scpi = await Scpi.connect(config.hwHost, config.hwPort);
    try {
        for (const [slot, name] of Object.entries(slots)) {
            const expected = MODULE_MODELS[name] ?? name;
            const model = await scpi.queryStr(`SYST:SLOT:MOD? ${slot}`);
            if (model !== expected) {
                t.skip(`slot ${slot}: needs ${expected}, BB3+ has ${model || "nothing"}`);
                return;
            }
        }
        await scpi.write("*RST");
        await scpi.write("*CLS");
        await fn(scpi, t);
    } finally {
        scpi.close();
    }
}

// Defines a test. options:
// - slots: the modules in the slots, e.g. { 1: "dcp405plus", 2: "dcp405plus" }
//   (module names: MODULE_TYPES of simulator.mjs)
// - simOnly: the test needs the simulator (SIMUlator commands), it is
//   skipped with --target hw
// - env: environment variables of the simulator, e.g. the test settings of
//   the module simulators ({ DCP405PLUS_SLOT2_U_OFFSET: "0.5" })
// - beforeStart(stateDir): changes the data folder of the simulator before it
//   starts (simulator only, use with simOnly)
// - args: more command line options of the simulator
// - changeSimulator(dir): changes the files of an own copy of the simulator,
//   e.g. a module library (lib/firmware.mjs)
// - timeout: ms, default 120000
// - other options of node:test (skip, todo, only)
// fn(bb3, t): bb3 is the SCPI client, t the node:test context.
export function test(name, options, fn) {
    if (typeof options === "function") {
        fn = options;
        options = {};
    }
    const { slots = {}, simOnly = false, env = {}, beforeStart = null, args = [], changeSimulator = null, timeout = 120000, ...rest } = options;
    if (simOnly && config.target === "hw") {
        rest.skip = "simulator only";
    }
    return nodeTest(name, { ...rest, timeout }, async t => {
        if (config.target === "hw") {
            await runOnHardware(t, slots, fn);
        } else {
            await runOnSimulator(t, slots, { env, beforeStart, args }, changeSimulator, fn);
        }
    });
}

// A new connection to a server of BB3+ (SCPI, push port) that has no free
// place for it: BB3+ closes it at once. True if it was closed within the
// time, false if it stayed open (it is closed then).
export function isClosedAtOnce(host, port, timeout = 3000) {
    return new Promise(resolve => {
        const socket = net.connect({ host, port });
        const timer = setTimeout(() => {
            socket.destroy();
            resolve(false);
        }, timeout);
        socket.on("close", () => {
            clearTimeout(timer);
            resolve(true);
        });
        socket.on("error", () => {});
    });
}

// Checks that actual is expected within a tolerance: abs, or rel times
// expected; the default is rel = 1e-6 (like pytest.approx).
export function assertNear(actual, expected, { abs, rel } = {}) {
    let tolerance;
    if (abs === undefined && rel === undefined) {
        tolerance = Math.max(1e-6 * Math.abs(expected), 1e-12);
    } else {
        tolerance = Math.max(abs ?? 0, (rel ?? 0) * Math.abs(expected));
    }
    if (!(Math.abs(actual - expected) <= tolerance)) {
        throw new AssertionError({
            message: `${actual} is not ${expected} ± ${tolerance}`,
            actual,
            expected,
            operator: "assertNear",
        });
    }
}

// The value of the key in the section of /config.txt of the simulator, once
// BB3+ has saved it as expected (or the value after the timeout).
export async function configValue(bb3, section, key, expected, timeoutMs = 5000) {
    const file = path.join(bb3.sim.stateDir, "storage", "config.txt");
    let value;
    for (const end = Date.now() + timeoutMs; ;) {
        let inSection = false;
        value = undefined;
        for (const line of fs.readFileSync(file, "utf8").split(/\r?\n/)) {
            const header = /^\[(.*)\]$/.exec(line.trim());
            if (header) {
                inSection = header[1] === section;
            } else if (inSection) {
                const [name, ...rest] = line.trim().split("=");
                if (name === key) {
                    value = rest.join("=");
                }
            }
        }
        if (value === expected || Date.now() > end) {
            return value;
        }
        await sleep(100);
    }
}
