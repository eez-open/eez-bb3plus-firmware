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

// The update of BB3+ (src/bb3/system_update/software_update.h) with a fake service
// (lib/fake-update.mjs). The real one is tested in tests/packaging/update.test.mjs.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";
import { fileURLToPath } from "node:url";

import { assertNear, newRunDir, test } from "../lib/bb3test.mjs";
import { MENU_SETTINGS, openMainMenu, touch } from "../lib/gui.mjs";
import { Scpi } from "../lib/scpi.mjs";

const FAKE = fileURLToPath(new URL("../lib/fake-update.mjs", import.meta.url));

// display coordinates
const SETTINGS_SYSTEM_INFO = [693, 365];
const SYSTEM_INFO_SYSTEM_UPDATE = [556, 452];
const UPDATE_SOFTWARE = [400, 71];
// the choice: the first of two items
const CHOICE_FIRST = [675, 140];
const DIALOG_YES = [556, 284];

// the options of a test, each with its own files
let count = 0;
function options(settings, extra = {}) {
    const dir = path.join(newRunDir({ all: false }), `software-update-${++count}`);
    fs.mkdirSync(dir, { recursive: true });
    const statusFile = path.join(dir, "status");
    const settingsFile = path.join(dir, "settings.json");
    fs.writeFileSync(settingsFile, JSON.stringify({ installed: "1.0.0", available: "1.1.0", ...settings }));
    const quote = text => `"${text}"`;
    return {
        slots: {},
        simOnly: true,
        env: {
            EEZ_BB3_UPDATE_COMMAND: [process.execPath, FAKE, statusFile, settingsFile].map(quote).join(" "),
            EEZ_BB3_UPDATE_STATUS: statusFile,
        },
        ...extra,
    };
}

async function info(bb3) {
    const answer = await bb3.query("SYST:UPD:SOFT?");
    const items = [...answer.matchAll(/(?:^|,)\s*(?:"((?:[^"]|"")*)"|([^,]*))/g)].map(m => m[1] ?? m[2].trim());
    const [state, running, available, previous, downloaded, restart, progress, text] = items;
    return { state, running, available, previous, downloaded, restart, progress, text };
}

// Waits for the state.
async function waitFor(bb3, state, timeout = 15000) {
    const deadline = Date.now() + timeout;
    for (;;) {
        const now = await info(bb3);
        if (now.state === state) {
            return now;
        }
        assert.ok(Date.now() < deadline, `state ${state} expected: ${JSON.stringify(now)}`);
        await sleep(50);
    }
}

async function act(bb3, command, state) {
    await bb3.write(`SYST:UPD:SOFT:${command}`);
    await waitFor(bb3, state);
    return waitFor(bb3, "IDLE");
}

test("not supported without a package", { slots: {}, simOnly: true }, async bb3 => {
    assert.equal((await info(bb3)).state, "NSUP");
    await bb3.expectError("SYST:UPD:SOFT:CHEC", -241);
});

test("check and download", options({}), async bb3 => {
    let now = await info(bb3);
    assert.deepEqual([now.state, now.running, now.available], ["IDLE", "0.1", ""]);
    await bb3.expectError("SYST:UPD:SOFT:DOWN", -200);

    await bb3.write("SYST:UPD:SOFT:CHEC");
    await bb3.expectError("SYST:UPD:SOFT:CHEC", -200);
    await waitFor(bb3, "CHEC");
    now = await waitFor(bb3, "IDLE");
    assert.deepEqual([now.available, now.downloaded], ["1.1.0", "0"]);

    // only in the developer mode, and only when it is downloaded
    await bb3.expectError("SYST:UPD:SOFT:INST", -203);
    await bb3.write("SYST:DEV ON");
    await bb3.expectError("SYST:UPD:SOFT:INST", -200);
    await bb3.expectError("SYST:UPD:SOFT:ROLL", -200);

    now = await act(bb3, "DOWN", "DOWN");
    assert.equal(now.downloaded, "1");
    assert.deepEqual(await bb3.errors(), []);
});

test("no package source: not an error", options({ noSource: true }), async bb3 => {
    const now = await act(bb3, "CHEC", "CHEC");
    assert.deepEqual([now.state, now.available, now.text], ["IDLE", "", "There is no package source of BB3+"]);
    assert.deepEqual(await bb3.errors(), []);
});

test("errors of the service", options({ fail: "check" }), async bb3 => {
    await bb3.write("SYST:UPD:SOFT:CHEC");
    await waitFor(bb3, "CHEC");
    assert.equal((await waitFor(bb3, "FAIL")).text, "The check failed");
});

test("the service can't be started", options({ refuse: true }), async bb3 => {
    await bb3.write("SYST:UPD:SOFT:CHEC");
    assert.equal((await waitFor(bb3, "FAIL")).text, "The update service can't be started");
});

test("SYST:UPD:SOFT:CHEC:AUTO", options({}), async bb3 => {
    assert.equal(await bb3.query("SYST:UPD:SOFT:CHEC:AUTO?"), "1");
    await bb3.write("SYST:UPD:SOFT:CHEC:AUTO OFF");
    assert.equal(await bb3.query("SYST:UPD:SOFT:CHEC:AUTO?"), "0");
});

// Waits until BB3+ ends, starts it again after the installation, as its service
// does, and returns the new connection.
async function restarted(bb3) {
    bb3.close();
    await bb3.sim.restart();
    const deadline = Date.now() + 20000;
    for (;;) {
        try {
            return await Scpi.connect(bb3.host, bb3.port);
        } catch (err) {
            assert.ok(Date.now() < deadline, err.message);
            await sleep(200);
        }
    }
}

test("install and go back", options({}, { slots: { 1: "dcp405plus" }, beforeStart: autoRecall }), async bb3 => {
    // the auto recall has ended
    await sleep(4000);
    await bb3.write("SYST:DEV ON");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 3.3");
    await act(bb3, "CHEC", "CHEC");
    await act(bb3, "DOWN", "DOWN");

    await bb3.write("SYST:UPD:SOFT:INST");
    let own = await restarted(bb3);
    try {
        await own.write("*WAI").catch(() => {});
        // the service is still installing
        assert.equal((await info(own)).state, "INST");
        const now = await waitFor(own, "IDLE");
        assert.deepEqual([now.available, now.previous, now.text], ["", "1.0.0", "BB3+ is updated to 1.1.0"]);
        // profile 0 was saved
        await sleep(4000);
        await own.write("INST:SEL CH1");
        assertNear(await own.queryFloat("VOLT?"), 3.3);

        await own.write("SYST:UPD:SOFT:ROLL");
        own = await restarted(Object.assign(own, { sim: bb3.sim }));
        await own.write("*WAI").catch(() => {});
        assert.equal((await waitFor(own, "IDLE")).text, "BB3+ is updated to 1.0.0");
    } finally {
        own.close();
    }
});

function autoRecall(stateDir) {
    const file = path.join(stateDir, "storage", "config.txt");
    fs.writeFileSync(file, fs.readFileSync(file, "utf8").replace("autoRecallEnabled=0", "autoRecallEnabled=1"));
}

test("GUI: check, download and install", options({}), async bb3 => {
    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await touch(bb3, SETTINGS_SYSTEM_INFO);
    await touch(bb3, SYSTEM_INFO_SYSTEM_UPDATE);
    // the only item: check
    await touch(bb3, UPDATE_SOFTWARE);
    await touch(bb3, CHOICE_FIRST);
    await sleep(2000);
    assert.equal((await info(bb3)).available, "1.1.0");
    // the message that there is a new version is shown for a while
    await sleep(6000);
    // the first item: install, it is downloaded first
    await touch(bb3, UPDATE_SOFTWARE);
    await touch(bb3, CHOICE_FIRST);
    await sleep(4000);
    assert.equal((await info(bb3)).downloaded, "1");
    await touch(bb3, DIALOG_YES);
    const own = await restarted(bb3);
    own.close();
});
