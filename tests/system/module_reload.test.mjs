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
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import {
    PAGE,
    USER_SWITCH_3,
    isModulePage,
    openSlotSettings,
    touch,
    touchWindow,
    waitForGui,
    waitForPage,
} from "../lib/gui.mjs";
import { readRecording } from "../lib/dlog.mjs";
import { PushClient } from "../lib/push.mjs";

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
    await waitForGui(bb3);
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

test("module reload: the settings page of the module on the page stack is shown again, of the new assets", options, async bb3 => {
    await openSlotSettings(bb3, 1);

    await reload(bb3);
    await waitForPage(bb3, isModulePage, "the settings of slot 1 after the reload");

    // "Current limit and OCP" of the DCP405+ settings: the page of the new
    // assets works
    const settings = await bb3.queryInt("DEBU:PAGE?");
    await touch(bb3, [190, 135]);
    await waitForPage(bb3, page => isModulePage(page) && page !== settings, "the page opened from the settings");

    // user switch 3 steps back one page at a time: the settings are over the
    // main page, as before the reload
    await touchWindow(bb3, USER_SWITCH_3);
    await waitForPage(bb3, page => page === settings, "the settings of slot 1 again");
    await touchWindow(bb3, USER_SWITCH_3);
    await waitForPage(bb3, page => page === PAGE.MAIN, "the main page");
    assert.match(await bb3.query("*IDN?"), /BB3/);
    assertNoFlowErrors(bb3);
});

test("module reload: the data logging goes on, its file has no values meanwhile", options, async bb3 => {
    await bb3.write('SENS:DLOG:ITEM1 "U",(@101)');
    await bb3.write("SENS:DLOG:PER 0.01");
    await bb3.write("SENS:DLOG:TIME 60");
    await bb3.write('INIT:DLOG "/Recordings/reload.dlog"');
    await sleep(1500);
    await reload(bb3);
    await sleep(2500);
    await bb3.write("ABOR:DLOG");
    const { rows, duration } = readRecording(path.join(bb3.sim.stateDir, "storage", "Recordings", "reload.dlog"));
    assertNear(rows.length * 0.01, duration, { abs: 0.02 });
    const missing = rows.map(({ values }, i) => (Number.isNaN(values[0]) ? i : -1)).filter(i => i !== -1);
    assert.ok(missing.length > 0 && missing.length < rows.length / 2, `${missing.length} of ${rows.length}`);
    // one break
    assert.equal(missing.at(-1) - missing[0] + 1, missing.length);
    assert.ok(missing[0] > 50 && missing.at(-1) < rows.length - 50, `${missing[0]} - ${missing.at(-1)}`);
});

test("module reload: an unknown slot or a slot without a module", options, async bb3 => {
    await bb3.expectError("DEBU:MOD:REL 3", -241);
    await bb3.expectError("DEBU:MOD:REL 6", -222);
});

// The broken SPI link of slot 3 on a BB3+ (ISSUES BB3-23): nothing of the
// assets of the reload comes (from the second assets request on the first
// frame of the assets is lost, module-bridge-local.cpp). The module keeps its
// assets and the description of its firmware, it works after the resync.
test(
    "module reload: assets that don't arrive keep the assets and the description of the firmware",
    { ...options, env: { EEZ_BB3_SIM_ASSETS_LOST: "1:2:1" } },
    async bb3 => {
        const before = await bb3.query("SYST:UPD:MOD? 1");
        assert.match(before, /"DCP405\+"/);
        await bb3.write("INST:SEL CH1");
        await bb3.write("VOLT 6");

        await reload(bb3);

        assert.equal(await bb3.query("SYST:UPD:MOD? 1"), before);
        assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 1"), "DCP405+");
        await bb3.write("INST:SEL CH1");
        assertNear(await bb3.queryFloat("VOLT?"), 6);
        const messages = debugLog(bb3, "module").map(record => record.msg ?? "");
        assert.equal(messages.filter(msg => /assets reloaded/.test(msg)).length, 0);
        assert.deepEqual(await bb3.errors(), []);
    }
);

// The read of the assets of the reload ends at a lost frame (ISSUES BB3-24, the
// second frame of the second assets request, module-bridge-local.cpp). The
// module goes on sending the rest of its assets when the link runs again: BB3+
// skips them, nothing of them is taken for a record.
test(
    "module reload: the rest of the assets after a lost frame is not taken for records",
    { ...options, env: { EEZ_BB3_SIM_ASSETS_LOST: "1:2-2:2" } },
    async bb3 => {
        await bb3.write("INST:SEL CH1");
        await bb3.write("VOLT 6");

        await reload(bb3);
        await sleep(500);

        await bb3.write("INST:SEL CH1");
        assertNear(await bb3.queryFloat("VOLT?"), 6);
        const messages = debugLog(bb3, "module").map(record => record.msg ?? "");
        assert.equal(messages.filter(msg => /assets reloaded/.test(msg)).length, 0);
        assert.deepEqual(messages.filter(msg => /Invalid record/.test(msg)), []);
        assert.deepEqual(await bb3.errors(), []);
    }
);

////////////////////////////////////////////////////////////////////////////////
// Push port

test("module reload: the push port gets the catalog again, the sample subscriptions of the slot end", options, async bb3 => {
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        await push.command("SUBS:FIEL 100");
        await push.command('SUBS:SAMP 1,"u.mon",0.1');
        await push.command('SUBS:SAMP 2,"u.mon",0.1');
        await sleep(500);
        const before = push.catalogs(1).length;
        assert.ok(before >= 1);

        await reload(bb3);
        await sleep(500);

        const after = push.catalogs(1);
        assert.ok(after.length > before, `${after.length} catalogs`);
        assert.equal(after.at(-1).state, "ok");
        assert.ok(after.at(-1).fields.some(field => field.name === "u.mon"));

        // read on the SCPI connection: the subscriptions are of the push
        // connection, its output comes as frames
        const frames = push.frames.length;
        await push.command('SUBS:SAMP? 1,"u.mon"');
        await push.command('SUBS:SAMP? 2,"u.mon"');
        assert.deepEqual(push.outputs(frames).map(Number), [0, 0.1]);
    } finally {
        push.close();
    }
});
