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

// The fields diag of the DCP405+ and the MIO168+ (the module's diag.c): what their page
// Diagnostics shows.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { REPO_ROOT } from "./bb3test.mjs";

// the names of the parts in the order of their bits: diag_item_t of diag.h, without
// DIAG_
const readParts = module =>
    [...fs.readFileSync(path.join(REPO_ROOT, "modules", `module-${module}`, "src", "diag.h"), "utf8").matchAll(/^    DIAG_(\w+), /gm)].map(([, name]) => name);

export class ModuleDiag {
    constructor(bb3, slot, module) {
        this.bb3 = bb3;
        this.slot = slot;
        this.parts = readParts(module);
        assert.ok(this.parts.length > 5, this.parts.join());
    }

    async get(field) {
        return Number.parseFloat(await this.bb3.query(`DEBU:MOD:FIEL? ${this.slot},"diag.${field}"`));
    }

    async #getParts(field) {
        const bits = await this.get(field);
        return this.parts.filter((_, i) => bits & (1 << i));
    }

    // the names of the parts with an error, a warning, and not checked
    async getState() {
        const state = {
            errors: await this.#getParts("errors"),
            warnings: await this.#getParts("warnings"),
            notChecked: await this.#getParts("not_checked")
        };
        return Object.fromEntries(Object.entries(state).filter(([, parts]) => parts.length > 0));
    }

    // The module updates the fields once per second, the first time a second after its
    // start.
    async waitForState(expected, timeoutMs = 10000) {
        for (const end = Date.now() + timeoutMs; ; ) {
            const state = (await this.get("loops_per_second")) > 0 ? await this.getState() : null;
            try {
                assert.deepEqual(state, expected);
                return;
            } catch (err) {
                if (Date.now() > end) {
                    throw err;
                }
            }
            await sleep(100);
        }
    }

    async waitFor(field, expected, timeoutMs = 10000) {
        for (const end = Date.now() + timeoutMs; ; ) {
            const value = await this.get(field);
            if (value === expected) {
                return;
            }
            assert.ok(Date.now() < end, `diag.${field} is ${value}, not ${expected}`);
            await sleep(100);
        }
    }
}

// The events of the module, from the debug log: the test has to start with logEvents.
export const logEvents = stateDir => {
    fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[debug_log]\n\tlevel=1\n");
};

export function readEvents(bb3) {
    const dir = path.join(bb3.sim.stateDir, "storage", "Debug");
    return fs
        .readdirSync(dir)
        .filter(name => name.endsWith(".jsonl"))
        .sort()
        .flatMap(name => fs.readFileSync(path.join(dir, name), "utf8").split("\n"))
        .filter(line => line)
        .map(line => JSON.parse(line))
        .filter(record => record.cat === "event");
}

// The debug log is written in the background.
export async function waitForEvent(bb3, text, timeoutMs = 10000) {
    for (const end = Date.now() + timeoutMs; ; ) {
        const events = readEvents(bb3);
        const event = events.find(record => record.msg?.includes(text));
        if (event) {
            return event;
        }
        assert.ok(Date.now() < end, `no event "${text}": ${JSON.stringify(events)}`);
        await sleep(250);
    }
}
