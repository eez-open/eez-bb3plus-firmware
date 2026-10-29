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

// Instead of bb3-plus-update@<action>.service in the tests of the software update:
// writes the states of the action into the status file, as packaging/bb3-plus/update.
//
//     node fake-update.mjs <status file> <settings file> <action>
//
// The settings (JSON): available (the version in the repository), installed,
// fail (the action that fails), refuse (the service can't be started), noSource (there
// is no package source).

import { spawn } from "node:child_process";
import fs from "node:fs";
import { fileURLToPath } from "node:url";

const [statusFile, settingsFile, action, run] = process.argv.slice(2);
const settings = JSON.parse(fs.readFileSync(settingsFile, "utf8"));
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));

function read() {
    const status = { state: "idle", installed: settings.installed, available: "", previous: "", downloaded: 0, size: 0, progress: -1, message: "", finished: "", time: 0, source: 1 };
    if (fs.existsSync(statusFile)) {
        for (const line of fs.readFileSync(statusFile, "utf8").split("\n")) {
            const pos = line.indexOf("=");
            if (pos > 0) {
                status[line.slice(0, pos)] = line.slice(pos + 1);
            }
        }
    }
    return status;
}

const status = read();

function write(values) {
    Object.assign(status, values);
    const text = Object.entries(status).map(([key, value]) => `${key}=${value}\n`).join("");
    fs.writeFileSync(statusFile + ".new", text);
    // a reader can have it open (Windows)
    for (let i = 0; ; i++) {
        try {
            fs.renameSync(statusFile + ".new", statusFile);
            return;
        } catch (err) {
            if (i === 50) {
                throw err;
            }
            Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 10);
        }
    }
}

const now = () => Math.floor(Date.now() / 1000);

async function main() {
    if (settings.refuse) {
        process.exitCode = 1;
        return;
    }
    if (run === undefined) {
        // systemctl start --no-block
        spawn(process.execPath, [fileURLToPath(import.meta.url), statusFile, settingsFile, action, "run"], { detached: true, stdio: "ignore", windowsHide: true }).unref();
        return;
    }

    const states = { check: "checking", download: "downloading", install: "installing", rollback: "installing" };
    write({ state: states[action], progress: -1, message: "", finished: "" });
    await sleep(700);
    if (settings.fail === action) {
        write({ state: "failed", message: `The ${action} failed`, finished: action === "install" ? "failed" : "", time: now() });
        return;
    }
    if (action === "check" && settings.noSource) {
        write({ state: "idle", available: "", downloaded: 0, size: 0, time: now(), source: 0 });
    } else if (action === "check") {
        write({ state: "idle", available: settings.available, downloaded: 0, size: 1000, time: now(), source: 1 });
    } else if (action === "download") {
        for (let progress = 0; progress <= 100; progress += 25) {
            write({ progress });
            await sleep(200);
        }
        write({ state: "idle", progress: -1, downloaded: 1, size: 0 });
    } else {
        // BB3+ ends now
        await sleep(6000);
        const to = action === "install" ? status.available : status.previous;
        write({ state: "idle", available: "", previous: action === "install" ? status.installed : "", installed: to, downloaded: 0, message: `BB3+ is updated to ${to}`, finished: "installed", time: now() });
    }
}

main();
