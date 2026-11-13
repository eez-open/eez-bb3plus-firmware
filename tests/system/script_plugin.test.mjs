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

// The scripts of script language plugins (src/bb3/scripting/script-plugin.h),
// run by the plugin of the tests (tests/script-plugin/script-test.c, built
// with the simulator). Its .bb3test scripts are command lists; each command
// writes a line to <script>.out next to the script, "end" when the script
// ends.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { openMainMenu, touch } from "../lib/gui.mjs";

const options = {
    slots: { 1: "demo-psu" },
    simOnly: true,
    beforeStart: stateDir => {
        fs.mkdirSync(scriptsFolder(stateDir), { recursive: true });
        // the file manager sorts by name, so the folders have fixed places
        fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[file_manager]\n\tsortFilesOption=0\n");
    }
};

function scriptsFolder(stateDir) {
    return path.join(stateDir, "storage", "Scripts");
}

// writes /Scripts/<name> with the commands
function writeScript(bb3, name, commands) {
    fs.writeFileSync(path.join(scriptsFolder(bb3.sim.stateDir), name), commands.join("\n") + "\n");
}

// the lines the script wrote, [] if none yet
function readOutput(bb3, name) {
    try {
        return fs.readFileSync(path.join(scriptsFolder(bb3.sim.stateDir), name + ".out"), "utf8").split("\n").filter(line => line !== "");
    } catch {
        return [];
    }
}

async function waitFor(condition, timeoutMs = 5000) {
    for (let waited = 0; waited < timeoutMs; waited += 50) {
        if (await condition()) {
            return;
        }
        await sleep(50);
    }
    assert.fail("timeout");
}

async function waitForIdle(bb3) {
    await waitFor(async () => (await bb3.queryStr("SCR:RUN?")) === "");
}

// the records of the debug log (storage/Debug/*.jsonl) with the category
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

// waits until the debug log (written in the background) has a record of the
// category whose message starts with the text
async function waitForLog(bb3, category, text) {
    await waitFor(() => debugLog(bb3, category).some(record => record.msg.startsWith(text)));
}

function samePath(a, b) {
    const normalize = p => (process.platform === "win32" ? path.resolve(p).toLowerCase() : path.resolve(p));
    return normalize(a) === normalize(b);
}

test("script plugin: runs a script with SCPI, the script ends by itself", options, async bb3 => {
    await bb3.write("DEBU:LOG:LEV 1");
    writeScript(bb3, "run.bb3test", [
        "# the description of the script",
        "path",
        "scpi *IDN?",
        "scpi INST CH1",
        "scpi VOLT 3",
        "scpi VOLT?",
        "scpi FOO:BAR",
        "scpi SYST:ERR?",
        "log hello from the script"
    ]);

    await bb3.write('SCR:RUN "/Scripts/run.bb3test"');
    await waitFor(() => readOutput(bb3, "run.bb3test").includes("end"));
    await waitForIdle(bb3);

    const output = readOutput(bb3, "run.bb3test");
    assert.equal(output.length, 8, output.join("\n"));
    assert.ok(samePath(output[0], path.join(scriptsFolder(bb3.sim.stateDir), "run.bb3test")), output[0]);
    assert.match(output[1], /^0 Envox,EEZ BB3\+/);
    assert.equal(output[2], "0 ");
    assert.equal(output[3], "0 ");
    assert.match(output[4], /^0 3(\.0*)?$/);
    // the error is the result of the message and is in the error queue of
    // the script's context
    assert.equal(output[5], "-113 ");
    assert.equal(output[6], '0 -113,"Undefined header;FOO:BAR"');
    assert.equal(output[7], "end");

    // the commands of the script set the module, the script's errors stay
    // in its own context
    await bb3.write("INST CH1");
    assert.equal(parseFloat(await bb3.query("VOLT?")), 3);
    assert.deepEqual(await bb3.errors(), []);

    await waitForLog(bb3, "script", "Script ended: run.bb3test");
    const messages = debugLog(bb3, "script").map(record => record.msg);
    assert.ok(messages.includes("Script started: run.bb3test (Test)"), messages.join("\n"));
    assert.ok(messages.includes("run.bb3test: hello from the script"), messages.join("\n"));
});

test("script plugin: SCRipt:STOP ends a sleep, the script runs again", options, async bb3 => {
    writeScript(bb3, "sleep.bb3test", ["sleep 60000"]);

    for (let run = 0; run < 2; run++) {
        await bb3.write('SCR:RUN "/Scripts/sleep.bb3test"');
        await sleep(300);
        assert.equal(await bb3.queryStr("SCR:RUN?"), "/Scripts/sleep.bb3test");

        await bb3.write("SCR:STOP");
        await waitForIdle(bb3);
        assert.deepEqual(readOutput(bb3, "sleep.bb3test"), ["stopped", "end"]);
    }
    assert.deepEqual(await bb3.errors(), []);
});

test("script plugin: the stop calls stop() of the plugin", options, async bb3 => {
    writeScript(bb3, "spin.bb3test", ["spin"]);

    await bb3.write('SCR:RUN "/Scripts/spin.bb3test"');
    await sleep(300);
    assert.equal(await bb3.queryStr("SCR:RUN?"), "/Scripts/spin.bb3test");

    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
    assert.deepEqual(readOutput(bb3, "spin.bb3test"), ["stop called", "end"]);
});

test("script plugin: the error of a script is reported once", options, async bb3 => {
    await bb3.write("DEBU:LOG:LEV 1");
    writeScript(bb3, "error.bb3test", ["error test failure"]);

    await bb3.write('SCR:RUN "/Scripts/error.bb3test"');
    await waitForIdle(bb3);

    await waitForLog(bb3, "script", "Script ended: error.bb3test");
    const errors = debugLog(bb3, "script").filter(record => record.sev === "error");
    assert.equal(errors.length, 1, JSON.stringify(errors));
    assert.equal(errors[0].msg, "Script error: error.bb3test: test failure");

    await waitFor(() => debugLog(bb3, "event").some(record => record.sev === "error"));
    const events = debugLog(bb3, "event").filter(record => record.sev === "error");
    assert.equal(events.length, 1, JSON.stringify(events));
    assert.ok(events[0].msg.startsWith("Script error: test failure"), events[0].msg);
});

test("script plugin: no plugin, missing file, already running", options, async bb3 => {
    // no plugin for the file extension
    await bb3.expectError('SCR:RUN "/Scripts/hello.lua"', 771);
    await bb3.expectError('SCR:RUN "/Scripts/missing.bb3test"', -256);
    assert.equal(await bb3.queryStr("SCR:RUN?"), "");

    writeScript(bb3, "wait.bb3test", ["wait"]);
    writeScript(bb3, "other.bb3test", ["log other"]);
    await bb3.write('SCR:RUN "/Scripts/wait.bb3test"');
    await sleep(300);
    await bb3.expectError('SCR:RUN "/Scripts/other.bb3test"', 770);
    assert.equal(await bb3.queryStr("SCR:RUN?"), "/Scripts/wait.bb3test");

    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
    assert.deepEqual(readOutput(bb3, "wait.bb3test"), ["stopped", "end"]);
    assert.deepEqual(readOutput(bb3, "other.bb3test"), []);
});

test("script plugin: the shutdown stops a running script", options, async bb3 => {
    writeScript(bb3, "wait.bb3test", ["wait"]);
    await bb3.write('SCR:RUN "/Scripts/wait.bb3test"');
    await sleep(300);
    assert.equal(await bb3.queryStr("SCR:RUN?"), "/Scripts/wait.bb3test");

    // SIMulator:EXIT; the simulator would be killed after the timeout
    const start = Date.now();
    await bb3.sim.stop(bb3, 8000);
    assert.ok(Date.now() - start < 6000, `the simulator took ${Date.now() - start} ms to exit`);
    assert.deepEqual(readOutput(bb3, "wait.bb3test"), ["stopped", "end"]);
});

// The scripts view of the file manager lists the scripts a plugin runs, the
// name without the extension; a touch starts the script.
test("script plugin: the file manager starts a script", options, async bb3 => {
    const MENU_FILES = [400, 204];
    const FILES_SCRIPTS = [495, 310];
    const SCRIPTS_FIRST = [140, 124];

    writeScript(bb3, "first.bb3test", ["# the first script", "wait"]);
    await sleep(2000);
    await openMainMenu(bb3);
    await touch(bb3, MENU_FILES);
    await touch(bb3, FILES_SCRIPTS);
    await touch(bb3, SCRIPTS_FIRST);
    await waitFor(async () => (await bb3.queryStr("SCR:RUN?")) === "/Scripts/first.bb3test");

    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
    assert.deepEqual(readOutput(bb3, "first.bb3test"), ["stopped", "end"]);
});
