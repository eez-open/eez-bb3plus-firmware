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

// A client that is gone without closing its connection (no FIN, no RST: e.g.
// the DHCP server took its address away) is disconnected by BB3+ in about
// 30 s, and its place (4 on the SCPI port, 4 on the push port) is free again.
// BB3+ asks for TCP keepalive on the connections it accepts, and for an end to
// a connection whose data isn't acknowledged (the push port sends all the
// time, the keepalive never starts there).
//
// Linux only (ss, ip). The tests that take a client address away need a
// network namespace of their own, else they are skipped:
//
//     unshare -rn node tests/run.mjs tests/system/tcp_keepalive.test.mjs

import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import fs from "node:fs";
import net from "node:net";
import { setTimeout as sleep } from "node:timers/promises";

import { PushClient } from "../lib/push.mjs";
import { Scpi, isClosedAtOnce, test } from "../lib/bb3test.mjs";

// a client that is gone is disconnected in about this time (ms)
const GONE_CLIENT_TIMEOUT_MS = 30000;
// what the tests wait for that, the timers of TCP are not exact
const GONE_CLIENT_WAIT_MS = 45000;

const LINUX_ONLY = process.platform !== "linux" && "needs ss (Linux)";

// True in a network namespace of its own (unshare -rn), where the tests may
// add addresses to lo and take them away: a user namespace (not the identity
// map of the whole uid range) whose network can be changed. The loopback
// interface is brought up for the simulator.
function hasOwnNetwork() {
    if (process.platform !== "linux") {
        return false;
    }
    try {
        const uidMap = fs.readFileSync("/proc/self/uid_map", "utf8").trim().split(/\s+/);
        if (uidMap[0] === "0" && uidMap[1] === "0" && uidMap[2] === "4294967295") {
            return false;
        }
        execFileSync("ip", ["link", "set", "lo", "up"], { stdio: "ignore" });
        return true;
    } catch {
        return false;
    }
}

const OWN_NETWORK_ONLY = !hasOwnNetwork() && "needs a network namespace of its own: unshare -rn";

// a client address on lo of the own network namespace
function addAddress(address) {
    execFileSync("ip", ["addr", "add", `${address}/32`, "dev", "lo"], { stdio: "ignore" });
}

// the client address is gone, a second time does nothing
function deleteAddress(address) {
    try {
        execFileSync("ip", ["addr", "del", `${address}/32`, "dev", "lo"], { stdio: "ignore" });
    } catch {
        // not there any more
    }
}

// The time (ms) until the keepalive timer of the BB3+ side of the connection
// from clientPort to serverPort is due, undefined if it has none.
function getKeepaliveDue(serverPort, clientPort) {
    const output = execFileSync(
        "ss",
        ["-tnoH", "state", "established", `( sport = :${serverPort} and dport = :${clientPort} )`],
        { encoding: "utf8" }
    );
    // with one state ss writes no state column
    assert.notEqual(output.trim(), "", `ss has no connection from port ${clientPort} to port ${serverPort}`);
    const timer = output.match(/timer:\(keepalive,([^,]+),\d+\)/);
    if (!timer) {
        return undefined;
    }
    // ss writes e.g. "14sec", "9.874ms" (9 s 874 ms), "1min5sec", "120min"
    const parts = timer[1].match(/^(?:(\d+)min)?(?:(\d+)(?:sec|\.))?(?:(\d+)ms)?$/);
    assert.ok(parts, `the keepalive timer "${timer[1]}" of ss`);
    const [, minutes = 0, seconds = 0, ms = 0] = parts;
    return (Number(minutes) * 60 + Number(seconds)) * 1000 + Number(ms);
}

// BB3+ opens the push port a bit after the SCPI port: until then a connection is
// refused, tried again for 5 s.
async function connectSocket(host, port, localAddress) {
    const deadline = performance.now() + 5000;
    for (;;) {
        try {
            return await new Promise((resolve, reject) => {
                const socket = net.connect({ host, port, localAddress }, () => resolve(socket));
                socket.once("error", reject);
            });
        } catch (error) {
            if (error.code !== "ECONNREFUSED" || performance.now() >= deadline) {
                throw error;
            }
        }
        await sleep(20);
    }
}

// The keepalive timer of the connection, as soon as BB3+ has accepted it.
async function waitForKeepaliveDue(serverPort, clientPort) {
    for (let i = 0; i < 40; i++) {
        const due = getKeepaliveDue(serverPort, clientPort);
        if (due !== undefined) {
            return due;
        }
        await sleep(50);
    }
    return undefined;
}

// Until the server has a free place again: the time it took (ms).
async function waitForFreePlace(host, port) {
    const start = performance.now();
    while (await isClosedAtOnce(host, port, 1000)) {
        if (performance.now() - start > GONE_CLIENT_WAIT_MS) {
            assert.fail(`no free place on port ${port} ${GONE_CLIENT_WAIT_MS / 1000} s after the client was gone`);
        }
        await sleep(500);
    }
    return Math.round(performance.now() - start);
}

test("an idle connection of the SCPI port, the push port and the debugger gets keepalive probes", { simOnly: true, skip: LINUX_ONLY }, async bb3 => {
    const servers = { SCPI: bb3.port, push: bb3.sim.pushPort, debugger: bb3.sim.debuggerPort };
    const sockets = [];
    try {
        for (const [name, port] of Object.entries(servers)) {
            const socket = await connectSocket(bb3.host, port);
            sockets.push(socket);
            const due = await waitForKeepaliveDue(port, socket.localPort);
            assert.notEqual(due, undefined, `${name}: the connection has no keepalive timer`);
            assert.ok(due <= GONE_CLIENT_TIMEOUT_MS, `${name}: the first keepalive probe in ${due} ms`);
        }
    } finally {
        sockets.forEach(socket => socket.destroy());
    }
});

test("the SCPI place of a client whose address was taken away is free again", { simOnly: true, skip: OWN_NETWORK_ONLY }, async (bb3, t) => {
    const address = "10.9.9.2";
    addAddress(address);
    let client;
    const others = [];
    try {
        // like Studio: *IDN? and then nothing
        client = await connectSocket(bb3.host, bb3.port, address);
        client.on("error", () => {});
        client.write("*IDN?\n");
        await new Promise(resolve => client.once("data", resolve));

        // the harness connection, this one and two more: all the places taken
        others.push(await Scpi.connect(bb3.host, bb3.port), await Scpi.connect(bb3.host, bb3.port));
        assert.ok(await isClosedAtOnce(bb3.host, bb3.port), "a fifth connection is refused");

        deleteAddress(address);
        t.diagnostic(`free again after ${await waitForFreePlace(bb3.host, bb3.port)} ms`);
    } finally {
        client?.destroy();
        others.forEach(other => other.close());
        deleteAddress(address);
    }
});

test("the push place of a client whose address was taken away while samples flow is free again", { slots: { 1: "dcp405plus" }, simOnly: true, skip: OWN_NETWORK_ONLY }, async (bb3, t) => {
    const address = "10.9.9.3";
    addAddress(address);
    let gone;
    const others = [];
    try {
        gone = await PushClient.connect(bb3.host, bb3.sim.pushPort, address);
        gone.socket.on("error", () => {});
        assert.deepEqual(await gone.command('SUBS:SAMP 1,"u.mon",0.001'), []);
        const frames = gone.frames.length;
        await sleep(500);
        assert.ok(gone.frames.length > frames + 10, "the samples come");

        for (let i = 0; i < 3; i++) {
            others.push(await PushClient.connect(bb3.host, bb3.sim.pushPort));
        }
        assert.ok(await isClosedAtOnce(bb3.host, bb3.sim.pushPort), "a fifth connection is refused");

        deleteAddress(address);
        t.diagnostic(`free again after ${await waitForFreePlace(bb3.host, bb3.sim.pushPort)} ms`);
    } finally {
        gone?.close();
        others.forEach(other => other.close());
        deleteAddress(address);
    }
});
