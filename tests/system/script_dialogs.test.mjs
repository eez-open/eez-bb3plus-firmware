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

// The dialogs of BB3+ for a Python script (bb3.gui.confirm, select,
// input_number, input_integer, input_text, message, error;
// src/bb3/scripting/script_gui.cpp): the answer comes as an event, no BB3+
// thread waits.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";
import { fileURLToPath } from "node:url";

import { test } from "../lib/bb3test.mjs";
import { USER_SWITCH_1, enterOnKeypad, touch, touchWindow } from "../lib/gui.mjs";

const DEMO_RES = path.join(path.dirname(fileURLToPath(import.meta.url)), "..", "scripts", "demo-script", "demo-script.res");

// the dialogs (display coordinates)
const NO = [428, 284];
const YES = [556, 284];
const SELECT_ITEM = index => [400, 184 + 56 * index];
const KEYPAD_CANCEL = [305, 424];
const TEXT_OK = [677, 406];

const options = {
    slots: { 1: "demo-psu" },
    simOnly: true,
    beforeStart: stateDir => {
        fs.mkdirSync(scriptsFolder(stateDir), { recursive: true });
        fs.copyFileSync(DEMO_RES, path.join(scriptsFolder(stateDir), "demo-script.res"));
    }
};

function scriptsFolder(stateDir) {
    return path.join(stateDir, "storage", "Scripts");
}

function writeScript(bb3, name, lines) {
    fs.writeFileSync(path.join(scriptsFolder(bb3.sim.stateDir), name), lines.join("\n") + "\n");
}

// Python writes "\r\n" on Windows
function readLines(bb3, name) {
    try {
        return fs.readFileSync(path.join(scriptsFolder(bb3.sim.stateDir), name), "utf8").split(/\r?\n/).filter(line => line !== "");
    } catch {
        return [];
    }
}

async function waitFor(condition, timeoutMs = 10000) {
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

// the script writes "ready" when it shows the first dialog (it waits for
// the first answer) and a line for each answer
async function runDialogs(bb3, name, lines) {
    writeScript(bb3, name, ["import bb3", 'log = open("dialogs.txt", "w", buffering=1)', ...lines]);
    await bb3.write(`SCR:RUN "/Scripts/${name}"`);
    await waitFor(() => readLines(bb3, "dialogs.txt").includes("ready"));
    await sleep(1000);
}

test("dialogs: confirm, select and the keypads, without a GUI", options, async bb3 => {
    await runDialogs(bb3, "dialogs.py", [
        'log.write("ready\\n")',
        'log.write(f"confirm {bb3.gui.confirm(\'Discharge now?\')}\\n")',
        'log.write(f"confirm {bb3.gui.confirm(\'Again?\')}\\n")',
        'log.write(f"select {bb3.gui.select([\'Off\', \'Voltage\', \'Current\'], 1)}\\n")',
        'log.write(f"number {bb3.gui.input_number(\'Voltage\', 0, 40, value=12, unit=\'V\')!r}\\n")',
        'log.write(f"integer {bb3.gui.input_integer(\'Count\', 0, 10, value=3)!r}\\n")',
        'log.write(f"text {bb3.gui.input_text(\'Name\', \'abc\')!r}\\n")',
        'log.write(f"cancel {bb3.gui.input_number(\'Current\', 0, 5)!r}\\n")',
        'bb3.gui.message("Done")',
        'bb3.gui.error("Not really an error")',
        'log.write("end\\n")'
    ]);

    await touch(bb3, YES);
    await touch(bb3, NO);
    await touch(bb3, SELECT_ITEM(2));
    await enterOnKeypad(bb3, "5.51");
    await enterOnKeypad(bb3, "7");
    await touch(bb3, TEXT_OK);
    await touch(bb3, KEYPAD_CANCEL);
    await waitForIdle(bb3);

    assert.deepEqual(readLines(bb3, "dialogs.txt"), [
        "ready",
        "confirm True",
        "confirm False",
        "select 2",
        "number 5.51",
        "integer 7",
        "text 'abc'",
        "cancel None",
        "end"
    ]);
});

test("dialogs: a front panel button cancels the dialog", options, async bb3 => {
    await runDialogs(bb3, "button.py", ['log.write("ready\\n")', 'log.write(f"confirm {bb3.gui.confirm(\'Discharge now?\')}\\n")']);
    // the button goes back from the dialog
    await touchWindow(bb3, USER_SWITCH_1);
    await waitForIdle(bb3);
    assert.deepEqual(readLines(bb3, "dialogs.txt"), ["ready", "confirm None"]);
});

test("dialogs: the stop closes the open dialog", options, async bb3 => {
    await runDialogs(bb3, "stop.py", ['log.write("ready\\n")', 'log.write(f"confirm {bb3.gui.confirm(\'Discharge now?\')}\\n")']);
    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
    assert.deepEqual(readLines(bb3, "dialogs.txt"), ["ready"]);

    // the dialog is gone: a new script's dialog works
    await runDialogs(bb3, "again.py", ['log.write("ready\\n")', 'log.write(f"confirm {bb3.gui.confirm(\'Again?\')}\\n")']);
    await touch(bb3, YES);
    await waitForIdle(bb3);
    assert.deepEqual(readLines(bb3, "dialogs.txt"), ["ready", "confirm True"]);
});

test("dialogs: wrong arguments", options, async bb3 => {
    writeScript(bb3, "wrong.py", [
        "import bb3",
        "errors = []",
        "for f in [",
        "    lambda: bb3.gui.select([]),",
        "    lambda: bb3.gui.select(['a'], 3),",
        "    lambda: bb3.gui.input_number('x', 5, 1),",
        "    lambda: bb3.gui.input_text('x', min_chars=5, max_chars=1),",
        "]:",
        "    try:",
        "        f()",
        '        errors.append("no error")',
        "    except Exception as e:",
        "        errors.append(type(e).__name__)",
        'open("wrong.txt", "w").write(" ".join(errors) + "\\n")'
    ]);
    await bb3.write('SCR:RUN "/Scripts/wrong.py"');
    await waitForIdle(bb3);
    assert.deepEqual(readLines(bb3, "wrong.txt"), ["ValueError ValueError ValueError ValueError"]);
});

test("dialogs: over the GUI of the script, the GUI stays", options, async bb3 => {
    const START = [124, 424];
    await runDialogs(bb3, "over.py", [
        'ui = bb3.gui.open("demo-script.res")',
        '@ui.on_action("start")',
        "def start():",
        '    log.write("start\\n")',
        'log.write("ready\\n")',
        'log.write(f"confirm {bb3.gui.confirm(\'Start?\')}\\n")',
        "bb3.run()"
    ]);
    await touch(bb3, YES);
    await touch(bb3, START);
    await waitFor(() => readLines(bb3, "dialogs.txt").length >= 3);
    assert.deepEqual(readLines(bb3, "dialogs.txt"), ["ready", "confirm True", "start"]);
    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
});
