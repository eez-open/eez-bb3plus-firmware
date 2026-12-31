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

// MMEMory:DOWNload to BB3+ (src/bb3/storage/file_transfer.cpp): the client goes
// away in the middle, and the progress page is closed at the end.

import assert from "node:assert/strict";
import fs from "node:fs";
import net from "node:net";
import path from "node:path";

import { test } from "../lib/bb3test.mjs";
import { activePage, PAGE, touch, waitForPage } from "../lib/gui.mjs";

// Abort of the progress page, display coordinates
const ABORT = [516, 288];

const BLOCK = `MMEM:DOWN:DATA #41000${"x".repeat(1000)}`;

async function connect(host, port) {
    const socket = net.connect({ host, port });
    await new Promise((resolve, reject) => {
        socket.once("connect", resolve);
        socket.once("error", reject);
    });
    socket.on("data", () => {});
    return socket;
}

async function waitForMainPage(bb3) {
    await waitForPage(bb3, page => page === PAGE.MAIN, "the main page");
}

async function waitForProgressPage(bb3) {
    await waitForPage(bb3, page => page === PAGE.PROGRESS, "the progress page", 10000);
}

for (const [name, getPort] of [
    ["SCPI port", bb3 => bb3.port],
    ["push port", bb3 => bb3.sim.pushPort]
]) {
    test(`MMEMory:DOWNload ends when its client is gone (${name})`, { slots: {}, simOnly: true }, async bb3 => {
        const file = path.join(bb3.sim.stateDir, "storage", "a.bin");
        await waitForMainPage(bb3);

        const client = await connect(bb3.host, getPort(bb3));
        client.write(`MMEM:DOWN:FNAM "/a.bin"\nMMEM:DOWN:SIZE 20000\n${BLOCK}\n`);
        await waitForProgressPage(bb3);
        assert.equal(fs.statSync(file).size, 1000);

        // another client that goes away changes nothing
        const other = await connect(bb3.host, getPort(bb3));
        other.write("*IDN?\n");
        await new Promise(resolve => other.once("data", resolve));
        other.destroy();
        await new Promise(resolve => setTimeout(resolve, 500));
        assert.equal(await activePage(bb3), PAGE.PROGRESS);
        assert.ok(fs.existsSync(file));

        // the page is closed and the part of the file deleted
        client.destroy();
        await waitForPage(bb3, page => page === PAGE.MAIN, "after the connection was closed", 5000);
        assert.equal(fs.existsSync(file), false);
        await bb3.expectError(BLOCK, -259);

        // the next download works
        await bb3.write('MMEM:DOWN:FNAM "/a.bin"');
        await bb3.write(BLOCK);
        await bb3.write('MMEM:DOWN:FNAM ""');
        assert.equal(fs.statSync(file).size, 1000);
        await waitForPage(bb3, page => page === PAGE.MAIN, "after the next download", 5000);
    });
}

test("Abort on the display ends MMEMory:DOWNload", { slots: {}, simOnly: true }, async bb3 => {
    await waitForMainPage(bb3);
    await bb3.write('MMEM:DOWN:FNAM "/a.bin"');
    await bb3.write(BLOCK);
    await waitForProgressPage(bb3);
    await touch(bb3, ABORT);
    await waitForPage(bb3, page => page === PAGE.MAIN, "after Abort", 5000);
    await bb3.expectError(BLOCK, -259);
    assert.equal(fs.existsSync(path.join(bb3.sim.stateDir, "storage", "a.bin")), false);

    // the next download has its page
    await bb3.write('MMEM:DOWN:FNAM "/a.bin"');
    await bb3.write(BLOCK);
    await waitForProgressPage(bb3);
    await bb3.write('MMEM:DOWN:FNAM ""');
    await waitForPage(bb3, page => page === PAGE.MAIN, "after the next download", 5000);
});

test("MMEMory:COPY during a download leaves no progress page", { slots: {}, simOnly: true }, async bb3 => {
    // the copy takes some frames, so both operations have their page
    fs.writeFileSync(path.join(bb3.sim.stateDir, "storage", "big.bin"), Buffer.alloc(20 * 1024 * 1024));
    bb3.timeout = 30000;
    await waitForMainPage(bb3);

    for (let i = 0; i < 3; i++) {
        await bb3.write('MMEM:DOWN:FNAM "/a.bin"');
        await bb3.write(BLOCK);
        await waitForProgressPage(bb3);
        // both end in the same frame
        await bb3.write('MMEM:COPY "/big.bin","/copy.bin"\nMMEM:DOWN:FNAM ""');
        await waitForPage(bb3, page => page === PAGE.MAIN, "after the download", 5000);
    }
});
