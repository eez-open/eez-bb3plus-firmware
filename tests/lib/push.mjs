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

// A push port client (src/bb3/push/push_protocol.h): the frames it got and
// the SCPI command lines it sends.

import net from "node:net";
import { setTimeout as sleep } from "node:timers/promises";

export const FRAME_SCPI_OUTPUT = 1;
export const FRAME_SCPI_DONE = 2;
export const FRAME_FIELD_CATALOG = 5;

// the frames of a push port connection: [type, payload]
export class PushClient {
    // the push thread opens the port a bit after the SCPI port
    static async connect(host, port) {
        for (let i = 0; ; i++) {
            try {
                return await new Promise((resolve, reject) => {
                    const client = new PushClient();
                    client.socket = net.connect({ host, port }, () => resolve(client));
                    client.socket.on("error", reject);
                    client.socket.on("data", data => client.onData(data));
                });
            } catch (err) {
                if (i == 50) {
                    throw err;
                }
            }
            await sleep(100);
        }
    }

    constructor() {
        this.buffer = Buffer.alloc(0);
        this.frames = [];
    }

    onData(data) {
        this.buffer = Buffer.concat([this.buffer, data]);
        while (this.buffer.length >= 5) {
            const length = this.buffer.readUInt32LE(0);
            if (this.buffer.length < 4 + length) {
                break;
            }
            this.frames.push([this.buffer[4], this.buffer.subarray(5, 4 + length)]);
            this.buffer = this.buffer.subarray(4 + length);
        }
    }

    // a command line, until its FRAME_SCPI_DONE
    async command(line) {
        const done = this.frames.filter(([type]) => type === FRAME_SCPI_DONE).length;
        this.socket.write(line + "\n");
        for (let i = 0; i < 100; i++) {
            if (this.frames.filter(([type]) => type === FRAME_SCPI_DONE).length > done) {
                return;
            }
            await sleep(50);
        }
        throw new Error(`no answer to ${line}`);
    }

    // the FRAME_SCPI_OUTPUT texts from the frame index on
    outputs(from = 0) {
        return this.frames
            .slice(from)
            .filter(([type]) => type === FRAME_SCPI_OUTPUT)
            .map(([, payload]) => payload.toString("utf8").trim());
    }

    // the catalogs (FRAME_FIELD_CATALOG) of the slot, the oldest first
    catalogs(slot) {
        return this.frames
            .filter(([type]) => type === FRAME_FIELD_CATALOG)
            .map(([, payload]) => JSON.parse(payload.toString("utf8")))
            .filter(catalog => catalog.slot === slot);
    }

    close() {
        this.socket.destroy();
    }
}
