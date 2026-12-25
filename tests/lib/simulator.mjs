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

// Starts and stops a BB3+ simulator for a test.
//
// Each simulator runs from its own folder with its own data folder (--state),
// its own TCP ports on 127.0.0.1 and no window, so it never touches the state
// or the ports of a simulator that the user runs at the same time. The module
// simulator libraries come from the simulator build folder, copied with the
// executable (see copySimulator), so the build folder isn't locked while the
// tests run.

import { spawn } from "node:child_process";
import fs from "node:fs";
import net from "node:net";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { Scpi, ScpiError } from "./scpi.mjs";

// module type of each module simulator library (module-<name>.dll/.so/.dylib),
// the module type of its metadata (MODULE_INFO_TYPE of module_fields.h)
export const MODULE_TYPES = {
    dcp405plus: 0x999a,
    mio168plus: 0x9999,
    bio2210: 0x999e,
    "demo-psu": 0x999c,
    basic: 0x999b,
    "demo-scope": 0x999d,
};

// SYSTem:SLOT:MODel? of each module
export const MODULE_MODELS = {
    dcp405plus: "DCP405+",
    mio168plus: "MIO168+",
    bio2210: "BIO2210",
};

export const NUM_SLOTS = 5;

// firmware.cpp
const RESTART_EXIT_CODE = 10;

const EXE_NAME = process.platform === "win32" ? "bb3-plus.exe" : "bb3-plus";
const LIBRARY_EXT = { win32: ".dll", darwin: ".dylib" }[process.platform] ?? ".so";

// the folders of the Python script plugin next to the executable: its runner
// and bb3 package, the embeddable Python (Windows)
const SIMULATOR_FOLDERS = ["script-python", "python"];

export function defaultBuildDir(repoRoot) {
    const sub = { win32: path.join("win64", "Debug"), darwin: "macos" }[process.platform] ?? "linux";
    return path.join(repoRoot, "src", "simulator", "build", sub);
}

// Copies the executable and the libraries (SDL, module simulators) into
// destDir, returns the path of the copied executable.
export function copySimulator(buildDir, destDir) {
    const exe = path.join(buildDir, EXE_NAME);
    if (!fs.existsSync(exe)) {
        throw new Error(`${exe} not found, build the simulator first (tests/README.md)`);
    }
    fs.mkdirSync(destDir, { recursive: true });
    for (const name of fs.readdirSync(buildDir)) {
        if (name === EXE_NAME || name.endsWith(LIBRARY_EXT)) {
            fs.copyFileSync(path.join(buildDir, name), path.join(destDir, name));
            if (name === EXE_NAME) {
                fs.chmodSync(path.join(destDir, name), 0o755);
            }
        }
    }
    for (const name of SIMULATOR_FOLDERS) {
        if (fs.existsSync(path.join(buildDir, name))) {
            fs.cpSync(path.join(buildDir, name), path.join(destDir, name), { recursive: true });
        }
    }
    return path.join(destDir, EXE_NAME);
}

export async function freePorts(count) {
    const servers = [];
    try {
        for (let i = 0; i < count; i++) {
            const server = net.createServer();
            await new Promise((resolve, reject) => {
                server.once("error", reject);
                server.listen(0, "127.0.0.1", resolve);
            });
            servers.push(server);
        }
        return servers.map(server => server.address().port);
    } finally {
        await Promise.all(servers.map(server => new Promise(resolve => server.close(resolve))));
    }
}

export function moduleType(name) {
    if (name === undefined || name === null) {
        return 0;
    }
    if (typeof name === "number") {
        return name;
    }
    if (!(name in MODULE_TYPES)) {
        throw new Error(`unknown module "${name}", known: ${Object.keys(MODULE_TYPES).join(", ")}`);
    }
    return MODULE_TYPES[name];
}

export class Simulator {
    // slots: { slot number (1-5): module name or module type }
    // beforeStart(stateDir): called after the data folder is written, before
    // the simulator starts
    // args: more command line options
    constructor(exe, runDir, slots, { show = false, env = {}, beforeStart = null, args = [] } = {}) {
        this.exe = exe;
        this.runDir = runDir;
        this.slots = { ...slots };
        this.show = show;
        this.env = env;
        this.beforeStart = beforeStart;
        this.args = args;
        this.stateDir = path.join(runDir, "state");
        this.logPath = path.join(runDir, "simulator.log");
        this.process = null;
        this.exitCode = null;
        this.scpiPort = null;
        this.pushPort = null;
        this.debuggerPort = null;
    }

    _writeState() {
        const storage = path.join(this.stateDir, "storage");
        fs.mkdirSync(storage, { recursive: true });
        let slotTypes = "";
        for (let slot = 1; slot <= NUM_SLOTS; slot++) {
            const type = moduleType(this.slots[slot]).toString(16).toUpperCase().padStart(4, "0");
            slotTypes += `slot${slot}=0x${type}\n`;
        }
        fs.writeFileSync(path.join(storage, "slot_types.txt"), slotTypes);
        // sound off (every SCPI error beeps), no profile auto-recall (it would
        // change the settings while a test runs)
        fs.writeFileSync(
            path.join(storage, "config.txt"),
            "[profile]\n\tautoRecallEnabled=0\n" +
                `[ethernet]\n\tenabled=1\n\tscpiPort=${this.scpiPort}\n` +
                "[sound]\n\tenabled=0\n\tclickEnabled=0\n"
        );
    }

    // Starts the simulator and waits until every module of the slots answers.
    // Returns the SCPI connection.
    async start(timeout = 60000) {
        [this.scpiPort, this.pushPort, this.debuggerPort] = await freePorts(3);
        fs.mkdirSync(this.runDir, { recursive: true });
        this._writeState();
        if (this.beforeStart) {
            this.beforeStart(this.stateDir);
        }
        this._spawn();
        const deadline = Date.now() + timeout;
        const scpi = await this._connect(deadline);
        try {
            // the errors of the power up test come at the first input of the
            // first client (their "**ERROR" lines), they stay in the error
            // queue for the test
            this.powerOnErrors = [];
            try {
                // a command without an answer (the client takes the line
                // after an error for the answer of *OPC?), *WAI does nothing
                await scpi.write("*WAI");
            } catch (err) {
                if (!(err instanceof ScpiError)) {
                    throw err;
                }
                this.powerOnErrors = err.errors;
            }
            await this._waitForModules(scpi, deadline);
        } catch (err) {
            scpi.close();
            throw err;
        }
        return scpi;
    }

    // Waits until the simulator ends with SYSTem:REStart (it doesn't start again
    // on its own) and starts it again with the same data folder and ports, as
    // systemd does with BB3+.
    async restart({ args = this.args, timeout = 30000 } = {}) {
        const timedOut = await Promise.race([this._exited.then(() => false), sleep(timeout, true, { ref: false })]);
        if (timedOut || this.exitCode !== RESTART_EXIT_CODE) {
            throw new Error(`SYSTem:REStart: ${timedOut ? "the simulator didn't end" : `exit code ${this.exitCode}`}`);
        }
        this.args = args;
        this.exitCode = null;
        this._spawn();
    }

    // Ends the simulator at once, as a power cut ends BB3+.
    async kill() {
        this.process.kill("SIGKILL");
        await this._exited;
    }

    // Starts the simulator that ended (kill, stop) again with the same data
    // folder and ports, waits for the modules and returns the SCPI connection.
    async startAgain(timeout = 60000) {
        this.exitCode = null;
        this._spawn();
        const deadline = Date.now() + timeout;
        const scpi = await this._connect(deadline);
        await this._waitForModules(scpi, deadline);
        return scpi;
    }

    _spawn() {
        const env = { ...process.env, ...this.env, SDL_AUDIODRIVER: "dummy" };
        if (!this.show) {
            // no window, the display is drawn with the software renderer
            // (DISPlay:DATA? works)
            env.SDL_VIDEODRIVER = "dummy";
        }
        const args = [
            "--state", this.stateDir,
            "--push-port", String(this.pushPort),
            "--debugger-port", String(this.debuggerPort),
            "--localhost",
            ...this.args,
        ];
        // the output goes to a file: a pipe that nobody reads blocks the simulator
        const log = fs.openSync(this.logPath, "w");
        try {
            this.process = spawn(this.exe, args, {
                cwd: this.runDir,
                env,
                stdio: ["ignore", log, log],
                windowsHide: !this.show,
            });
        } finally {
            fs.closeSync(log);
        }
        this._exited = new Promise(resolve => {
            this.process.once("exit", code => {
                this.exitCode = code;
                resolve();
            });
            this.process.once("error", err => {
                this.exitCode = -1;
                this.spawnError = err;
                resolve();
            });
        });
    }

    _running() {
        return this.process !== null && this.exitCode === null;
    }

    async _connect(deadline) {
        for (;;) {
            if (!this._running()) {
                const reason = this.spawnError ? this.spawnError.message : `exited with code ${this.exitCode}`;
                throw new Error(`simulator ${reason}\n${this.logTail()}`);
            }
            try {
                return await Scpi.connect("127.0.0.1", this.scpiPort);
            } catch {
                if (Date.now() > deadline) {
                    throw new Error(`simulator SCPI port ${this.scpiPort} not open\n${this.logTail()}`);
                }
                await sleep(100);
            }
        }
    }

    async _waitForModules(scpi, deadline) {
        for (const [slot, name] of Object.entries(this.slots)) {
            const expected = MODULE_MODELS[name];
            for (;;) {
                const model = await scpi.queryStr(`SYST:SLOT:MOD? ${slot}`);
                if (expected ? model === expected : model !== "") {
                    break;
                }
                if (Date.now() > deadline) {
                    throw new Error(`slot ${slot}: module ${name} not ready, model "${model}"\n${this.logTail()}`);
                }
                await sleep(100);
            }
        }
        // a module answers SYSTem:SLOT:MODel? before its power channels are
        // ready (power_channels::isOk: the module test and the first status);
        // until then INSTrument:SELect fails with "Hardware error"
        const count = await scpi.queryInt("SYST:CHAN:COUN?");
        for (let channel = 1; channel <= count; channel++) {
            for (;;) {
                try {
                    await scpi.write(`INST:SEL CH${channel}`);
                    break;
                } catch (err) {
                    if (!(err instanceof ScpiError) || err.code !== -240) {
                        throw err;
                    }
                    await scpi.errors();
                }
                if (Date.now() > deadline) {
                    throw new Error(`power channel CH${channel} not ready\n${this.logTail()}`);
                }
                await sleep(50);
            }
        }
        if (count > 0) {
            await scpi.write("INST:SEL CH1");
        }
    }

    // Ends the simulator with SIMUlator:EXIT over the connection scpi, kills it
    // if it is still running after timeout ms.
    async stop(scpi = null, timeout = 10000) {
        if (this.process === null) {
            return;
        }
        if (this._running() && scpi !== null) {
            try {
                scpi._send("SIMU:EXIT\n");
            } catch {
                // the connection is gone, the simulator gets killed below
            }
        }
        const timedOut = await Promise.race([this._exited.then(() => false), sleep(timeout, true, { ref: false })]);
        if (timedOut) {
            this.process.kill("SIGKILL");
            await this._exited;
        }
        this.process = null;
    }

    // The last lines of the simulator output.
    logTail(lines = 30) {
        try {
            const text = fs.readFileSync(this.logPath, "utf8");
            return text.split(/\r?\n/).slice(-lines).join("\n");
        } catch {
            return "";
        }
    }
}
