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

// Several connections of the SCPI port (MAX_SCPI_CLIENTS in src/bb3/platform/ethernet.h),
// each with its own SCPI context.

import assert from "node:assert/strict";
import net from "node:net";
import { setTimeout as sleep } from "node:timers/promises";

import { Scpi, test } from "../lib/bb3test.mjs";

const MAX_CLIENTS = 4;

// A connection that the server closes: true if it was closed within the time.
function isClosedAtOnce(host, port, timeout = 3000) {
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

// the first answer of a new connection waits for the power on errors (*WAI)
async function connect(bb3) {
    const client = await Scpi.connect(bb3.host, bb3.port);
    await client.write("*WAI").catch(() => client.errors());
    return client;
}

test("four clients, each with its own context", { slots: { 1: "demo-psu", 2: "dcp405plus" }, simOnly: true }, async bb3 => {
    const clients = [bb3];
    for (let i = 1; i < MAX_CLIENTS; i++) {
        clients.push(await connect(bb3));
    }

    // a fifth one is closed, it doesn't wait
    assert.ok(await isClosedAtOnce(bb3.host, bb3.port));

    // the status of the power up only for the first one
    assert.equal((await bb3.queryInt("*ESR?")) & 128, 128);
    for (const client of clients.slice(1)) {
        assert.equal((await client.queryInt("*ESR?")) & 128, 0);
    }

    // the error queue
    await assert.rejects(clients[1].write("NOT:A:COMMand"));
    assert.equal(await clients[2].query("SYST:ERR:COUN?"), "0");
    // the error stays in the queue of its client
    assert.equal(await clients[1].query("SYST:ERR:COUN?"), "1");

    // the selected channel
    await clients[0].write("INST:SEL CH1");
    await clients[3].write("INST:SEL CH2");
    assert.equal(await clients[0].query("INST:SEL?"), "(@101)");
    assert.equal(await clients[3].query("INST:SEL?"), "(@201)");

    // all at the same time, each gets its own answers
    const answers = await Promise.all(clients.map(async (client, i) => {
        const list = [];
        for (let k = 0; k < 20; k++) {
            list.push(await client.query(i % 2 ? "INST:SEL?" : "*IDN?"));
        }
        return list;
    }));
    answers.forEach((list, i) => {
        for (const answer of list) {
            if (i % 2) {
                assert.equal(answer, i === 3 ? "(@201)" : "(@101)");
            } else {
                assert.match(answer, /BB3/);
            }
        }
    });

    // a free place for a new one
    clients[2].close();
    await sleep(500);
    const another = await connect(bb3);
    assert.match(await another.query("*IDN?"), /BB3/);
    assert.equal(await another.query("SYST:ERR:COUN?"), "0");
    assert.ok(await isClosedAtOnce(bb3.host, bb3.port));

    for (const client of [clients[1], clients[3], another]) {
        client.close();
    }
});
