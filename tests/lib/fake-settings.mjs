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

// Instead of the service bb3-plus-settings in the tests of the settings of Linux: reads
// the request from the standard input, writes the answer, as packaging/bb3-plus/settings.
//
//     node fake-settings.mjs <state file> <log file>
//
// The state file (JSON) has the values of the status, and fail: { <action>: <message> }.
// A successful request changes it. The log file has a line (JSON) for each request,
// without those of the status.

import fs from "node:fs";

const [stateFile, logFile] = process.argv.slice(2);

const request = Object.fromEntries(
    fs.readFileSync(0, "utf8").split(/\r?\n/).filter(line => line.includes("="))
        .map(line => [line.slice(0, line.indexOf("=")), line.slice(line.indexOf("=") + 1)])
);

const state = JSON.parse(fs.readFileSync(stateFile, "utf8"));
const reply = (key, value) => process.stdout.write(`${key}=${value}\n`);

function setState(values) {
    Object.assign(state, values);
    const temp = `${stateFile}.${process.pid}`;
    fs.writeFileSync(temp, JSON.stringify(state));
    // a status request can be reading it (Windows)
    for (let i = 0; ; i++) {
        try {
            fs.renameSync(temp, stateFile);
            return;
        } catch (err) {
            if (i === 50) {
                throw err;
            }
            Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 10);
        }
    }
}

const ZONES = [
    "Africa/Abidjan", "America/Argentina/Buenos_Aires", "America/New_York", "Asia/Tokyo", "Etc/GMT+1",
    ...Array.from({ length: 40 }, (_, i) => `Europe/City_${String(i).padStart(2, "0")}`), "Europe/Zagreb", "GMT", "UTC",
];

const ACTIONS = {
    set_network: r => ({ network_method: r.method, network_address: r.address ?? "", network_prefix: r.prefix ?? "", network_gateway: r.gateway ?? "", network_dns: r.dns ?? "" }),
    set_host_name: r => ({ host_name: r.host_name }),
    set_time_zone: r => ({ time_zone: r.time_zone }),
    set_ntp: r => ({ ntp: r.enabled }),
    set_time: () => ({}),
    set_password: () => ({ password: "1" }),
    set_ssh: r => ({ ssh: r.enabled }),
};

if (request.action === "status") {
    for (const [key, value] of Object.entries(state)) {
        if (key !== "fail") {
            reply(key, value);
        }
    }
    reply("result", "ok");
} else {
    fs.appendFileSync(logFile, JSON.stringify(request) + "\n");
    const message = state.fail?.[request.action];
    if (message !== undefined) {
        reply("result", "error");
        reply("message", message);
    } else if (request.action === "time_zones") {
        ZONES.forEach(zone => reply("time_zone", zone));
        reply("result", "ok");
    } else {
        setState(ACTIONS[request.action](request));
        reply("result", "ok");
    }
}
