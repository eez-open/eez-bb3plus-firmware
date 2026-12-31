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

// MMEMory:UPLoad? to a client that is slow or goes away (src/bb3/platform/ethernet.cpp
// write, src/bb3/storage/file_transfer.cpp), of a file that grows meanwhile and of a
// text file.

import assert from "node:assert/strict";
import crypto from "node:crypto";
import fs from "node:fs";
import net from "node:net";
import path from "node:path";

import { test } from "../lib/bb3test.mjs";
import { FRAME_SCPI_OUTPUT, PushClient } from "../lib/push.mjs";

// a few seconds of upload: more than the socket buffers hold
const FILE_SIZE = 6 * 1024 * 1024;

function writeFile(bb3, name) {
    const data = crypto.randomBytes(FILE_SIZE);
    fs.writeFileSync(path.join(bb3.sim.stateDir, "storage", name), data);
    return data;
}

// The header of the arbitrary block: the offset of the data and its length,
// null while it is not complete.
function parseBlockHeader(received) {
    if (received.length < 2) {
        return null;
    }
    const digits = received[1] - 0x30;
    if (received.length < 2 + digits) {
        return null;
    }
    return { offset: 2 + digits, length: parseInt(received.subarray(2, 2 + digits).toString()) };
}

// A second connection that sends MMEM:UPL? and reads the answer. onData(socket,
// receivedLength) is called for each piece; resolves when the block (and the
// "\r\n" after it) is complete or the connection ends.
function upload(bb3, name, onData) {
    return new Promise((resolve, reject) => {
        const socket = net.connect({ host: bb3.host, port: bb3.port });
        const chunks = [];
        let receivedLength = 0;
        let header = null;
        let done = false;
        const finish = result => {
            if (!done) {
                done = true;
                resolve({ socket, receivedLength, ...result });
            }
        };
        socket.on("connect", () => socket.write(`MMEM:UPL? "/${name}"\n`));
        socket.on("data", chunk => {
            if (done) {
                return;
            }
            chunks.push(chunk);
            receivedLength += chunk.length;
            if (!header) {
                header = parseBlockHeader(Buffer.concat(chunks));
            }
            if (header && receivedLength >= header.offset + header.length + 2) {
                const received = Buffer.concat(chunks);
                finish({ block: { data: received.subarray(header.offset, header.offset + header.length) }, ended: false });
            } else {
                onData(socket, receivedLength);
            }
        });
        socket.on("end", () => finish({ block: null, ended: true }));
        socket.on("close", () => finish({ block: null, ended: true }));
        socket.on("error", error => {
            if (!done) {
                reject(error);
            }
        });
    });
}

function readLine(socket) {
    return new Promise((resolve, reject) => {
        let text = "";
        const onData = chunk => {
            text += chunk.toString("latin1");
            const i = text.indexOf("\n");
            if (i !== -1) {
                socket.off("data", onData);
                resolve(text.substring(0, i).trim());
            }
        };
        socket.on("data", onData);
        socket.once("close", () => reject(new Error("connection closed")));
    });
}

test("MMEMory:UPLoad? waits for a client that doesn't read for a while", { slots: {}, simOnly: true }, async bb3 => {
    const data = writeFile(bb3, "upload.bin");

    // the client doesn't read for 3 s, like Studio busy for a moment
    let paused = false;
    const result = await upload(bb3, "upload.bin", (socket, receivedLength) => {
        if (!paused && receivedLength > 300 * 1024) {
            paused = true;
            socket.pause();
            setTimeout(() => socket.resume(), 3000);
        }
    });

    assert.ok(paused);
    assert.equal(result.ended, false, `the connection ended after ${result.receivedLength} bytes`);
    assert.ok(result.block.data.equals(data));

    // the connection still works
    result.socket.write("*IDN?\n");
    assert.match(await readLine(result.socket), /BB3/);
    result.socket.destroy();
});

test("MMEMory:UPLoad? ends when the client is gone", { slots: {}, simOnly: true }, async bb3 => {
    writeFile(bb3, "upload.bin");

    let closedAt;
    const result = await upload(bb3, "upload.bin", (socket, receivedLength) => {
        if (!closedAt && receivedLength > 300 * 1024) {
            closedAt = Date.now();
            socket.destroy();
        }
    });
    assert.ok(closedAt);
    assert.equal(result.block, null);

    // the SCPI thread doesn't send the rest of the file to nobody: the next
    // command is executed at once, not after the upload time
    assert.match(await bb3.query("*IDN?"), /BB3/);
    const elapsed = Date.now() - closedAt;
    assert.ok(elapsed < 1500, `*IDN? answered ${elapsed} ms after the client closed`);
});

test("MMEMory:UPLoad? of a file that grows sends it as it was at the start", { slots: {}, simOnly: true }, async bb3 => {
    const data = writeFile(bb3, "upload.bin");

    // the debug log is written during its download
    let grown = false;
    const result = await upload(bb3, "upload.bin", (socket, receivedLength) => {
        if (!grown && receivedLength > 300 * 1024) {
            grown = true;
            fs.appendFileSync(path.join(bb3.sim.stateDir, "storage", "upload.bin"), crypto.randomBytes(1024 * 1024));
        }
    });

    assert.ok(grown);
    assert.ok(result.block.data.equals(data));

    // no error, and nothing after the block
    result.socket.write("SYST:ERR?\n");
    assert.equal(await readLine(result.socket), '0,"No error"');
    result.socket.destroy();
});

test("MMEMory:UPLoad? sends a text file in full pieces, not line by line", { slots: {}, simOnly: true }, async bb3 => {
    const text = "0.123456,1.234567\r\n".repeat(5000);
    fs.writeFileSync(path.join(bb3.sim.stateDir, "storage", "lines.csv"), text);

    // the push port gives each piece of the output as a frame
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        assert.deepEqual(await push.command('MMEM:UPL? "/lines.csv"'), []);
        const pieces = push.frames.filter(([type]) => type === FRAME_SCPI_OUTPUT).map(([, payload]) => payload);
        const header = `#${String(text.length).length}${text.length}`;
        assert.equal(Buffer.concat(pieces).toString("latin1"), header + text + "\r\n");
        // 1024 bytes each (OUTPUT_BUFFER_SIZE of push.cpp), then the rest and the line end
        assert.equal(pieces.length, Math.ceil((header.length + text.length) / 1024) + 1);
    } finally {
        push.close();
    }
});
