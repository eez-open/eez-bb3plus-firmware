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

// SCPI client for the tests: one TCP connection to the SCPI port of BB3+.
//
// Every command is followed by *OPC?, so each call resolves when BB3+ has
// executed the command. BB3+ writes an error of a command to the connection as
// a line `**ERROR [<date time>]: <code>,"<message>"` (scpi.cpp, channelError);
// such a line makes the call reject with ScpiError. The error stays in the
// error queue as well: expectError() checks it and empties the queue.

import { AssertionError } from "node:assert";
import net from "node:net";
import { setTimeout as sleep } from "node:timers/promises";

const ERROR_LINE = /^\*\*ERROR(?: \[[^\]]*\])?: (-?\d+),"(.*)"$/;

export class ScpiError extends Error {
    constructor(command, errors) {
        const text = errors.map(([code, message]) => `${code},"${message}"`).join("; ");
        super(`${command}: ${text}`);
        this.name = "ScpiError";
        this.command = command;
        this.errors = errors; // [[code, message], ...]
        this.code = errors[0][0];
    }
}

function connectSocket(host, port, timeout) {
    return new Promise((resolve, reject) => {
        const socket = net.connect({ host, port });
        const timer = setTimeout(() => {
            socket.destroy();
            reject(new Error(`no connection to ${host}:${port}`));
        }, timeout);
        socket.once("connect", () => {
            clearTimeout(timer);
            socket.removeListener("error", onError);
            resolve(socket);
        });
        function onError(err) {
            clearTimeout(timer);
            reject(err);
        }
        socket.once("error", onError);
    });
}

export class Scpi {
    // Connects to host:port; timeout (ms) is for the connection and for each
    // answer.
    static async connect(host, port, timeout = 10000) {
        const socket = await connectSocket(host, port, timeout);
        return new Scpi(socket, host, port, timeout);
    }

    constructor(socket, host, port, timeout) {
        this.host = host;
        this.port = port;
        this.timeout = timeout;
        this.sim = null; // the Simulator, set by the test fixture
        this._socket = socket;
        this._socket.setNoDelay(true);
        this._buffer = Buffer.alloc(0);
        this._closed = false;
        this._error = null;
        this._wake = null;
        this._socket.on("data", data => {
            this._buffer = Buffer.concat([this._buffer, data]);
            this._notify();
        });
        this._socket.on("close", () => {
            this._closed = true;
            this._notify();
        });
        this._socket.on("error", err => {
            this._error = err;
            this._notify();
        });
    }

    close() {
        if (!this._closed) {
            this._closed = true;
            this._socket.destroy();
        }
    }

    // ------------------------------------------------------------------------
    // lines

    _notify() {
        const wake = this._wake;
        this._wake = null;
        if (wake) {
            wake();
        }
    }

    _send(text) {
        if (this._closed) {
            throw new Error(`${this.host}:${this.port} closed the connection`);
        }
        this._socket.write(Buffer.from(text, "latin1"));
    }

    // Waits until the buffer has more data (or the deadline passes).
    async _waitForData(deadline) {
        if (this._error) {
            throw this._error;
        }
        if (this._closed) {
            throw new Error(`${this.host}:${this.port} closed the connection`);
        }
        const remaining = deadline - Date.now();
        if (remaining <= 0) {
            throw new Error(`no response from ${this.host}:${this.port}`);
        }
        await new Promise(resolve => {
            const timer = setTimeout(resolve, remaining);
            this._wake = () => {
                clearTimeout(timer);
                resolve();
            };
        });
    }

    async _readLine() {
        const deadline = Date.now() + this.timeout;
        let index;
        while ((index = this._buffer.indexOf(10)) < 0) {
            await this._waitForData(deadline);
        }
        const line = this._buffer.subarray(0, index).toString("latin1");
        this._buffer = this._buffer.subarray(index + 1);
        return line.replace(/\r$/, "");
    }

    async _readExact(size) {
        const deadline = Date.now() + this.timeout;
        while (this._buffer.length < size) {
            await this._waitForData(deadline);
        }
        const data = this._buffer.subarray(0, size);
        this._buffer = this._buffer.subarray(size);
        return Buffer.from(data);
    }

    // Sends the command and *OPC?, returns the answer of a query.
    async _execute(command, isQuery) {
        this._send(command + "\n*OPC?\n");
        const errors = [];
        const data = [];
        let errorSeenAt = null;
        for (;;) {
            const line = await this._readLine();
            const match = ERROR_LINE.exec(line);
            if (match) {
                errors.push([parseInt(match[1]), match[2]]);
                errorSeenAt = data.length;
                continue;
            }
            if (line.startsWith("**")) {
                // other notices, e.g. **SRQ
                continue;
            }
            data.push(line);
            // *OPC? answers last: after an error, the next data line is it
            if (errorSeenAt !== null && data.length > errorSeenAt) {
                break;
            }
            if (data.length === (isQuery ? 2 : 1)) {
                break;
            }
        }
        if (errors.length > 0) {
            throw new ScpiError(command, errors);
        }
        if (data[data.length - 1] !== "1") {
            throw new Error(`${command}: unexpected response ${JSON.stringify(data)}`);
        }
        return isQuery ? data[0] : undefined;
    }

    // ------------------------------------------------------------------------
    // commands

    // Executes a command that has no answer.
    async write(command) {
        await this._execute(command, false);
    }

    // Executes a query, returns the answer as text.
    async query(command) {
        return this._execute(command, true);
    }

    // A query whose answer is a quoted string, returns it without quotes.
    async queryStr(command) {
        const answer = await this.query(command);
        if (answer.length >= 2 && answer[0] === '"' && answer[answer.length - 1] === '"') {
            return answer.slice(1, -1);
        }
        return answer;
    }

    async queryFloat(command) {
        const answer = await this.query(command);
        const value = Number(answer);
        if (answer.trim() === "" || Number.isNaN(value)) {
            throw new Error(`${command}: not a number: ${JSON.stringify(answer)}`);
        }
        return value;
    }

    async queryInt(command) {
        const answer = await this.query(command);
        if (!/^[+-]?\d+$/.test(answer.trim())) {
            throw new Error(`${command}: not an integer: ${JSON.stringify(answer)}`);
        }
        return parseInt(answer);
    }

    // A query whose answer is a definite length block (#<n><length><data>),
    // returns the data as a Buffer.
    async queryBlock(command) {
        return (await this.queryValueAndBlock(command)).data;
    }

    // The same with a number before the block: { value, data }, value undefined without it.
    async queryValueAndBlock(command) {
        this._send(command + "\n*OPC?\n");
        const errors = [];
        let value;
        for (;;) {
            let head = (await this._readExact(1)).toString("latin1");
            if (/\d/.test(head)) {
                while (!head.endsWith(",")) {
                    head += (await this._readExact(1)).toString("latin1");
                }
                value = Number(head.slice(0, -1));
                head = (await this._readExact(1)).toString("latin1");
            }
            if (head === "#") {
                break;
            }
            const line = head + (await this._readLine());
            const match = ERROR_LINE.exec(line);
            if (match) {
                errors.push([parseInt(match[1]), match[2]]);
                if ((await this._readLine()) === "1") {
                    throw new ScpiError(command, errors);
                }
            } else if (!line.startsWith("**")) {
                throw new Error(`${command}: unexpected response ${JSON.stringify(line)}`);
            }
        }
        const data = await this._readBlockAfterHash();
        if ((await this._readLine()) !== "") {
            throw new Error(`${command}: no line end after the block`);
        }
        if ((await this._readLine()) !== "1") {
            throw new Error(`${command}: no *OPC? response`);
        }
        return { value, data };
    }

    async _readBlockAfterHash() {
        const digits = parseInt((await this._readExact(1)).toString("latin1"));
        const length = parseInt((await this._readExact(digits)).toString("latin1"));
        return this._readExact(length);
    }

    // A block that BB3+ sends without a query (Upload file in its GUI), without a line end.
    async readBlock() {
        const head = (await this._readExact(1)).toString("latin1");
        if (head !== "#") {
            throw new Error(`not a block: ${JSON.stringify(head + (await this._readLine()))}`);
        }
        return this._readBlockAfterHash();
    }

    // The display as a JPEG image (DISPlay:DATA?).
    async screenshot() {
        return this.queryBlock("DISP:DATA?");
    }

    // Reads and empties the error queue, returns [[code, message], ...].
    async errors() {
        const result = [];
        for (;;) {
            const answer = await this.query("SYST:ERR?");
            const comma = answer.indexOf(",");
            const code = parseInt(answer.slice(0, comma));
            if (code === 0) {
                return result;
            }
            result.push([code, answer.slice(comma + 1).replace(/^"|"$/g, "")]);
        }
    }

    // Executes the command and checks that it fails with the error code.
    // Empties the error queue. Returns the ScpiError.
    async expectError(command, code) {
        try {
            await this._execute(command, command.includes("?"));
        } catch (err) {
            if (!(err instanceof ScpiError)) {
                throw err;
            }
            await this.errors();
            if (err.code !== code) {
                throw new AssertionError({ message: `${command}: expected error ${code}, got ${err.message}` });
            }
            return err;
        }
        throw new AssertionError({ message: `${command}: expected error ${code}, but it succeeded` });
    }

    // Waits for an error that BB3+ reports in the background (e.g. a fault of
    // a power channel, it comes with the next command): *WAI until it fails,
    // at most timeout ms, and checks that it fails with the error code.
    // Empties the error queue. Returns the ScpiError.
    async waitForError(code, timeout = 5000) {
        const deadline = Date.now() + timeout;
        for (;;) {
            try {
                await this._execute("*WAI", false);
            } catch (err) {
                if (!(err instanceof ScpiError)) {
                    throw err;
                }
                await this.errors();
                if (err.code !== code) {
                    throw new AssertionError({ message: `expected error ${code}, got ${err.message}` });
                }
                return err;
            }
            if (Date.now() > deadline) {
                throw new AssertionError({ message: `no error ${code} within ${timeout} ms` });
            }
            await sleep(100);
        }
    }
}
