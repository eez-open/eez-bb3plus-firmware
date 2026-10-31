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

// The reload of a module (Module::reload): its assets (pages, flows, fields,
// SCPI commands) are replaced without a restart of BB3+, as after a firmware
// update with other assets. DEBUg:MODule:RELoad reloads also the same assets,
// the simulator can't change the assets of a running module.

import assert from "node:assert/strict";
import fs from "node:fs";
import net from "node:net";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { MENU_MODULE_SETTINGS, USER_SWITCH_1, openMainMenu, touch, touchWindow } from "../lib/gui.mjs";

const slots = { 1: "dcp405plus", 2: "demo-psu" };

const options = {
    slots,
    simOnly: true,
    // the flow errors are checked in the debug log
    beforeStart: stateDir => {
        fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[debug_log]\n\tlevel=1\n");
    }
};

// display coordinates of the output (the OFF / ON tile) of the slot view of
// slot 1 on the main page
const OUTPUT_TILE_1 = [133, 225];

// what a reload replaced is freed 10 s after it (RETIRED_FREE_DELAY_MS)
const RETIRED_FREE_DELAY_MS = 10000;

function debugLog(bb3, category) {
    const dir = path.join(bb3.sim.stateDir, "storage", "Debug");
    const records = [];
    for (const file of fs.readdirSync(dir).filter(name => name.endsWith(".jsonl")).sort()) {
        for (const line of fs.readFileSync(path.join(dir, file), "utf8").split("\n")) {
            if (line) {
                const record = JSON.parse(line);
                if (record.cat === category) {
                    records.push(record);
                }
            }
        }
    }
    return records;
}

// after the reload the slot is resynced and BB3+ connects to the module again
async function waitModuleAnswers(bb3) {
    for (let i = 0; ; i++) {
        try {
            return await bb3.query("DIAG:INFO:REGS? (@101)");
        } catch (err) {
            if (i == 50) {
                throw err;
            }
        }
        await sleep(100);
    }
}

async function reload(bb3) {
    await bb3.write("DEBU:MOD:REL 1");
    await waitModuleAnswers(bb3);
}

function assertNoFlowErrors(bb3) {
    const errors = debugLog(bb3, "module").filter(record => record.type === "flow");
    assert.deepEqual(errors, []);
}

test("module reload: the module works after it, its settings and the other module stay", options, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 12");
    const readings = await bb3.queryInt("SIMU2:READ?");

    await reload(bb3);

    assert.equal(JSON.parse(await bb3.query("SYST:SLOT:FIRM? 1")).length > 0, true);
    await bb3.write("INST:SEL CH1");
    assertNear(await bb3.queryFloat("VOLT?"), 12);
    assert.match(await bb3.query("DIAG:INFO:REGS? (@101)"), /TMP126=/);
    assert.ok((await bb3.queryInt("SIMU2:READ?")) > readings);

    // the module flow of the new assets: a tap on the output turns it on
    await sleep(2000);
    await touch(bb3, OUTPUT_TILE_1);
    assert.equal(await bb3.queryInt("OUTP? (@101)"), 1);

    // after the old assets are freed
    await sleep(RETIRED_FREE_DELAY_MS + 1000);
    await touch(bb3, OUTPUT_TILE_1);
    assert.equal(await bb3.queryInt("OUTP? (@101)"), 0);

    const messages = debugLog(bb3, "module").map(record => record.msg ?? "");
    assert.equal(messages.filter(msg => /assets reloaded/.test(msg)).length, 1);
    assert.equal(messages.filter(msg => /replaced by a reload are freed/.test(msg)).length, 1);
    assertNoFlowErrors(bb3);
});

test("module reload: three times in a row", options, async bb3 => {
    for (let i = 0; i < 3; i++) {
        await reload(bb3);
    }
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 7");
    assertNear(await bb3.queryFloat("VOLT?"), 7);
    assertNoFlowErrors(bb3);
});

test("module reload: the page of the module on the page stack is closed", options, async bb3 => {
    await openMainMenu(bb3);
    await touch(bb3, MENU_MODULE_SETTINGS[1]);

    await reload(bb3);

    // the module settings page of the new assets opens again
    await touch(bb3, MENU_MODULE_SETTINGS[1]);
    await touchWindow(bb3, USER_SWITCH_1);
    assert.match(await bb3.query("*IDN?"), /BB3/);
    assertNoFlowErrors(bb3);
});

test("module reload: refused while the data logging runs", options, async bb3 => {
    await bb3.write('SENS:DLOG:FUNC:VOLT ON,(@101)');
    await bb3.write("SENS:DLOG:PER 0.01");
    await bb3.write("SENS:DLOG:TIME 60");
    await bb3.write('INIT:DLOG "/Recordings/reload.dlog"');
    try {
        await bb3.expectError("DEBU:MOD:REL 1", -200);
    } finally {
        await bb3.write("ABOR:DLOG");
    }
});

test("module reload: an unknown slot or a slot without a module", options, async bb3 => {
    await bb3.expectError("DEBU:MOD:REL 3", -241);
    await bb3.expectError("DEBU:MOD:REL 6", -222);
});

////////////////////////////////////////////////////////////////////////////////
// Push port

const FRAME_SCPI_DONE = 2;
const FRAME_FIELD_CATALOG = 5;

// the frames of a push port connection: [type, payload]
class PushClient {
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

test("module reload: the push port gets the catalog again, the sample subscriptions of the slot end", options, async bb3 => {
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        await push.command("SUBS:FIEL 100");
        await push.command('SUBS:SAMP 1,"ch_u_mon",0.1');
        await push.command('SUBS:SAMP 2,"u_mon",0.1');
        await sleep(500);
        const before = push.catalogs(1).length;
        assert.ok(before >= 1);

        await reload(bb3);
        await sleep(500);

        const after = push.catalogs(1);
        assert.ok(after.length > before, `${after.length} catalogs`);
        assert.equal(after.at(-1).state, "ok");
        assert.ok(after.at(-1).fields.some(field => field.name === "ch_u_mon"));

        // read on the SCPI connection: the subscriptions are of the push
        // connection, its output comes as frames
        const frames = push.frames.length;
        await push.command('SUBS:SAMP? 1,"ch_u_mon"');
        await push.command('SUBS:SAMP? 2,"u_mon"');
        const outputs = push.frames.slice(frames).filter(([type]) => type === 1).map(([, payload]) => payload.toString("utf8").trim());
        assert.deepEqual(outputs.map(Number), [0, 0.1]);
    } finally {
        push.close();
    }
});
