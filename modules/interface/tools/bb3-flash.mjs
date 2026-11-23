#!/usr/bin/env node
/*
 * EEZ BB3+ module interface
 *
 * MIT License
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

// Uploads a firmware to a module in a slot of BB3+, over SCPI:
//
//     node bb3-flash.mjs [options] <slot> <file>
//
// See "Upload the firmware" in docs/module_firmware.md. Needs only Node.js 18 or
// newer.

import fs from "node:fs";
import net from "node:net";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";
import { parseArgs } from "node:util";

const USAGE = `usage: node bb3-flash.mjs [options] <slot> <file>

  slot             1 to 5, or sysmcu
  file             the firmware, .bin or .hex

  --host HOST      host name or address of BB3+ (default bb3plus)
  --port PORT      its SCPI port (default 5025)
  --developer-mode turn on the developer mode of BB3+, it is needed
  --info           only print the description of the firmware in the file
  --no-restart     don't restart BB3+ when the new firmware needs it
  -h, --help       this text

All outputs of BB3+ are switched off during the upload.
`;

// the input buffer of BB3+ has 5000 bytes
const BLOCK_SIZE = 2048;
const UPDATES_DIR = "/Updates";

const ANSWER_TIMEOUT_MS = 10000;
const UPDATE_TIMEOUT_MS = 180000;
const RESTART_TIMEOUT_MS = 90000;

class ScpiError extends Error {
    constructor(code, message) {
        super(message);
        this.code = code;
    }
}

// One SCPI connection: every command is followed by *OPC?, an error comes as a
// line **ERROR: <code>,"<text>".
class Scpi {
    static connect(host, port) {
        return new Promise((resolve, reject) => {
            const socket = net.connect({ host, port });
            socket.setTimeout(5000, () => socket.destroy(new Error(`no answer from ${host}:${port}`)));
            socket.once("error", reject);
            socket.once("connect", () => {
                socket.setTimeout(0);
                socket.removeListener("error", reject);
                resolve(new Scpi(socket));
            });
        });
    }

    constructor(socket) {
        this.socket = socket;
        this.text = "";
        this.closed = null;
        this.wake = () => {};
        socket.setNoDelay(true);
        socket.on("data", data => {
            this.text += data.toString("latin1");
            this.wake();
        });
        socket.on("error", () => {});
        socket.on("close", () => {
            this.closed = new Error("BB3+ closed the connection");
            this.wake();
        });
    }

    close() {
        this.socket.destroy();
    }

    async readLine() {
        const deadline = Date.now() + ANSWER_TIMEOUT_MS;
        for (;;) {
            const end = this.text.indexOf("\n");
            if (end >= 0) {
                const line = this.text.slice(0, end).replace(/\r$/, "");
                this.text = this.text.slice(end + 1);
                return line;
            }
            if (this.closed) {
                throw this.closed;
            }
            const remaining = deadline - Date.now();
            if (remaining <= 0) {
                throw new Error("BB3+ doesn't answer");
            }
            await new Promise(resolve => {
                const timer = setTimeout(resolve, remaining);
                this.wake = () => {
                    clearTimeout(timer);
                    resolve();
                };
            });
        }
    }

    // command: string or Buffer. Returns the answer of a query.
    async send(command, isQuery = false) {
        if (this.closed) {
            throw this.closed;
        }
        this.socket.write(Buffer.concat([Buffer.from(command), Buffer.from("\n*OPC?\n")]));
        let error = null;
        const answer = [];
        for (;;) {
            const line = await this.readLine();
            const match = /^\*\*ERROR(?: \[[^\]]*\])?: (-?\d+),"(.*)"$/.exec(line);
            if (match) {
                error ??= new ScpiError(parseInt(match[1]), match[2]);
                continue;
            }
            if (line.startsWith("**")) {
                continue;
            }
            answer.push(line);
            if (error || answer.length === (isQuery ? 2 : 1)) {
                break;
            }
        }
        if (error) {
            throw error;
        }
        return answer[0];
    }

    query(command) {
        return this.send(command, true);
    }
}

// 1, "text with ""quotes""", NAME -> [ "1", "text with \"quotes\"", "NAME" ]
function splitAnswer(answer) {
    const items = [];
    for (const match of answer.matchAll(/\s*(?:"((?:[^"]|"")*)"|([^,]*))\s*(?:,|$)/g)) {
        if (match[0] !== "") {
            items.push(match[1] !== undefined ? match[1].replaceAll('""', '"') : match[2].trim());
        }
    }
    return items;
}

function quote(text) {
    return `"${text.replaceAll('"', '""')}"`;
}

async function uploadFile(scpi, filePath) {
    const name = path.basename(filePath).replace(/[^A-Za-z0-9._+-]/g, "_");
    const target = `${UPDATES_DIR}/${name}`;
    const data = fs.readFileSync(filePath);

    await scpi.send(`MMEM:MDIR ${quote(UPDATES_DIR)}`).catch(err => {
        if (!(err instanceof ScpiError)) {
            throw err;
        }
        // it exists already: *CLS below
    });
    await scpi.send("*CLS");

    await scpi.send(`MMEM:DOWN:FNAM ${quote(target)}`);
    await scpi.send(`MMEM:DOWN:SIZE ${data.length}`);
    for (let pos = 0; pos < data.length; pos += BLOCK_SIZE) {
        const block = data.subarray(pos, pos + BLOCK_SIZE);
        const size = String(block.length);
        await scpi.send(Buffer.concat([Buffer.from(`MMEM:DOWN:DATA #${size.length}${size}`), block]));
    }
    await scpi.send('MMEM:DOWN:FNAM ""');
    return target;
}

function describe(info) {
    const [target, name, brand, type, revision, version, , build] = splitAnswer(info);
    if (target === "NONE") {
        return "no description in the file";
    }
    const hex = value => "0x" + Number(value).toString(16).toUpperCase().padStart(4, "0");
    return `${brand} ${name} ${version} (${build})` + (target === "MOD" ? `, module type ${hex(type)}, revision ${hex(revision)}` : "");
}

// Prints the steps until the update ends. Returns the finish action.
async function followUpdate(scpi) {
    const deadline = Date.now() + UPDATE_TIMEOUT_MS;
    let last = "";
    for (;;) {
        const [state, progress, text, action] = splitAnswer(await scpi.query("SYST:UPD:STAT?"));
        const line = state === "RUNN" && progress !== "-1" ? `${text} ${progress} %` : text;
        if (process.stdout.isTTY) {
            process.stdout.write(`\r\x1b[K${line}${state === "RUNN" ? "" : "\n"}`);
        } else if (text !== last) {
            console.log(text);
        }
        last = text;
        if (state === "SUCC") {
            return action;
        }
        if (state !== "RUNN") {
            throw new Error("the update failed");
        }
        if (Date.now() > deadline) {
            throw new Error("the update doesn't end");
        }
        await sleep(200);
    }
}

async function restart(scpi, host, port) {
    console.log("Restarting BB3+");
    await scpi.send("SYST:RES").catch(err => {
        if (err instanceof ScpiError) {
            throw err;
        }
    });
    scpi.close();
    const deadline = Date.now() + RESTART_TIMEOUT_MS;
    // the old BB3+ may still accept a connection
    await sleep(3000);
    while (Date.now() < deadline) {
        try {
            const connection = await Scpi.connect(host, port);
            try {
                await connection.query("*IDN?");
                return connection;
            } catch {
                connection.close();
            }
        } catch {
            // not started yet
        }
        await sleep(1000);
    }
    throw new Error("BB3+ doesn't answer after the restart");
}

async function main() {
    const { values, positionals } = parseArgs({
        allowPositionals: true,
        options: {
            host: { type: "string", default: "bb3plus" },
            port: { type: "string", default: "5025" },
            "developer-mode": { type: "boolean", default: false },
            info: { type: "boolean", default: false },
            "no-restart": { type: "boolean", default: false },
            help: { type: "boolean", short: "h", default: false },
        },
    });
    const [slot, filePath] = positionals;
    if (values.help) {
        console.log(USAGE);
        return;
    }
    if (positionals.length !== 2 || !/^([1-5]|sysmcu)$/i.test(slot)) {
        console.error(USAGE);
        process.exitCode = 2;
        return;
    }
    if (!fs.existsSync(filePath)) {
        throw new Error(`no file ${filePath}`);
    }

    const port = parseInt(values.port);
    let scpi = await Scpi.connect(values.host, port).catch(err => {
        throw new Error(`no connection to ${values.host}:${port} (${err.message})`);
    });
    try {
        if (!values.info) {
            if (values["developer-mode"]) {
                await scpi.send("SYST:DEV ON");
            } else if ((await scpi.query("SYST:DEV?")) !== "1") {
                throw new Error("the developer mode of BB3+ is off, turn it on with --developer-mode");
            }
        }

        const target = await uploadFile(scpi, filePath);
        console.log(describe(await scpi.query(`SYST:UPD:INF? ${quote(target)}`)));
        if (values.info) {
            return;
        }

        const isSysmcu = !/^[1-5]$/.test(slot);
        await scpi.send(isSysmcu ? `SYST:UPD:SYSM ${quote(target)}` : `SYST:UPD:MOD ${slot},${quote(target)}`);
        const action = await followUpdate(scpi);

        if (action === "REST" && !values["no-restart"]) {
            scpi = await restart(scpi, values.host, port);
        }
        if (!isSysmcu && (action === "NONE" || (action === "REST" && !values["no-restart"]))) {
            const model = splitAnswer(await scpi.query(`SYST:SLOT:MOD? ${slot}`))[0];
            const firmware = splitAnswer(await scpi.query(`SYST:SLOT:FIRM? ${slot}`))[0];
            console.log(`Slot ${slot}: ${model}, firmware ${firmware}`);
        }
    } finally {
        scpi.close();
    }
}

main().catch(err => {
    console.error(`bb3-flash: ${err.message}`);
    process.exitCode = 1;
});
