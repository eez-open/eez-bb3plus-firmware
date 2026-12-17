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

// The GUI of a Python script (bb3.gui, src/bb3/scripting/script_gui.cpp):
// tests/scripts/demo-script/demo-script.res, built by EEZ Studio from the
// generated project (tests/scripts/make.mjs). Its page: the title, status,
// voltage (edited with the master action "edit"), a switch (output_on), an
// up-down (count, 0 - 100), the buttons Start and Stop (the native actions
// start and stop).

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";
import { fileURLToPath } from "node:url";

import { test } from "../lib/bb3test.mjs";
import {
    MENU_SCRIPTS,
    PAGE,
    USER_SWITCH_1,
    activePage,
    drag,
    enterOnKeypad,
    openMainMenu,
    scriptsItem,
    scriptsStop,
    touch,
    touchWindow
} from "../lib/gui.mjs";

const DIR = path.dirname(fileURLToPath(import.meta.url));
const DEMO_RES = path.join(DIR, "..", "scripts", "demo-script", "demo-script.res");
const APP_RES = path.join(DIR, "..", "apps", "flow-error", "flow-error.app");

// the widgets of the page (display coordinates)
const VOLTAGE = [224, 192];
const START = [124, 424];
const STOP = [348, 424];
const SWITCH = [74, 280];
const COUNT_DOWN = [264, 280];
const COUNT_UP = [432, 280];

const options = {
    slots: { 1: "demo-psu" },
    simOnly: true,
    beforeStart: stateDir => {
        const scripts = scriptsFolder(stateDir);
        fs.mkdirSync(scripts, { recursive: true });
        fs.copyFileSync(DEMO_RES, path.join(scripts, "demo-script.res"));
        fs.copyFileSync(APP_RES, path.join(scripts, "flow-error.app"));
    }
};

function scriptsFolder(stateDir) {
    return path.join(stateDir, "storage", "Scripts");
}

function writeScript(bb3, name, lines) {
    fs.writeFileSync(path.join(scriptsFolder(bb3.sim.stateDir), name), lines.join("\n") + "\n");
}

function readFile(bb3, name) {
    try {
        return fs.readFileSync(path.join(scriptsFolder(bb3.sim.stateDir), name), "utf8");
    } catch {
        return null;
    }
}

// Python writes "\r\n" on Windows
function readLines(bb3, name) {
    return (readFile(bb3, name) ?? "").split(/\r?\n/).filter(line => line !== "");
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

async function waitForIdle(bb3, timeoutMs) {
    await waitFor(async () => (await bb3.queryStr("SCR:RUN?")) === "", timeoutMs);
}

// the debug log records of the category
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

function scriptErrors(bb3) {
    return debugLog(bb3, "script").filter(record => record.sev === "error");
}

test("script GUI: set and get the variables, the errors", options, async bb3 => {
    await bb3.write("DEBU:LOG:LEV 1");
    writeScript(bb3, "values.py", [
        "import json",
        "import bb3",
        'ui = bb3.gui.open("demo-script.res")',
        'ui.status = "Hello"',
        "ui.voltage = 12.345",
        "ui.count = 7",
        "ui.output_on = True",
        'ui.mode = "Current"',
        "result = {",
        '    "status": ui.status, "voltage": ui.voltage, "count": ui.count,',
        '    "output_on": ui.output_on, "mode": ui.mode, "is_open": ui.is_open,',
        "}",
        "ui.mode = 1",
        'result["mode_by_value"] = ui.mode',
        "ui.count = 3.6",
        'result["count_rounded"] = ui.count',
        "errors = {}",
        "for name, f in [",
        '    ("unknown", lambda: setattr(ui, "nope", 1)),',
        '    ("unknown_get", lambda: ui.nope),',
        '    ("not_member", lambda: setattr(ui, "mode", 7)),',
        '    ("wrong_type", lambda: setattr(ui, "status", 5)),',
        '    ("page", lambda: ui.show_page("nope")),',
        '    ("missing", lambda: bb3.gui.open("missing.res")),',
        '    ("not_script", lambda: bb3.gui.open("flow-error.app")),',
        "]:",
        "    try:",
        "        f()",
        '        errors[name] = "no error"',
        "    except Exception as e:",
        "        errors[name] = type(e).__name__",
        'result["errors"] = errors',
        'result["still_open"] = ui.status',
        "ui.close()",
        'result["closed"] = ui.is_open',
        "try:",
        '    ui.status = "x"',
        "except RuntimeError:",
        '    result["after_close"] = "RuntimeError"',
        'json.dump(result, open("values.json", "w"))'
    ]);

    await bb3.write('SCR:RUN "/Scripts/values.py"');
    await waitForIdle(bb3);
    assert.deepEqual(scriptErrors(bb3), []);

    const result = JSON.parse(readFile(bb3, "values.json"));
    assert.deepEqual(result, {
        status: "Hello",
        voltage: 12.345,
        count: 7,
        output_on: true,
        mode: 2,
        is_open: true,
        mode_by_value: 1,
        count_rounded: 4,
        errors: {
            unknown: "AttributeError",
            unknown_get: "AttributeError",
            not_member: "ValueError",
            wrong_type: "TypeError",
            page: "AttributeError",
            missing: "FileNotFoundError",
            not_script: "ValueError"
        },
        still_open: "Hello",
        closed: false,
        after_close: "RuntimeError"
    });
});

test("script GUI: actions and edits of the user, the handlers", options, async bb3 => {
    await bb3.write("DEBU:LOG:LEV 1");
    writeScript(bb3, "events.py", [
        "import bb3",
        'ui = bb3.gui.open("demo-script.res")',
        "ui.count = 99",
        'log = open("events.txt", "w", buffering=1)',
        '@ui.on_action("start")',
        "def start():",
        '    log.write("action start\\n")',
        '@ui.on_action("stop")',
        "def stop():",
        '    log.write("action stop\\n")',
        "    ui.close()",
        '@ui.on_change("output_on")',
        "def output_on(value):",
        '    log.write(f"output_on {value}\\n")',
        '@ui.on_change("count")',
        "def count(value):",
        '    log.write(f"count {value}\\n")',
        'open("ready.txt", "w").write("ready")',
        "bb3.run()",
        'log.write("run returned\\n")'
    ]);

    await bb3.write('SCR:RUN "/Scripts/events.py"');
    await waitFor(() => readFile(bb3, "ready.txt") === "ready");
    await sleep(500);

    await touch(bb3, START);
    await touch(bb3, SWITCH);
    await touch(bb3, COUNT_UP);
    await touch(bb3, COUNT_UP);
    await touch(bb3, COUNT_DOWN);
    await waitFor(() => readLines(bb3, "events.txt").length >= 4);
    const lines = readLines(bb3, "events.txt");
    assert.equal(lines[0], "action start");
    assert.equal(lines[1], "output_on True");
    // the range of count is 0 - 100: the second up stays at 100
    assert.equal(lines[2], "count 100");
    assert.equal(lines[lines.length - 1], "count 99");
    assert.ok(lines.slice(3, -1).every(line => line === "count 100"), lines.join("\n"));

    // Stop: the handler closes the GUI, bb3.run() returns, the script ends
    await touch(bb3, STOP);
    await waitForIdle(bb3);
    assert.deepEqual(readLines(bb3, "events.txt").slice(-2), ["action stop", "run returned"]);
    assert.deepEqual(scriptErrors(bb3), []);
});

// The voltage widget has the master action "edit": the numeric keypad, with
// the range 0 - 40 V of the variable and its resolution 0.01.
test("script GUI: a float edited on the keypad", options, async bb3 => {
    writeScript(bb3, "keypad.py", [
        "import bb3",
        'ui = bb3.gui.open("demo-script.res")',
        "ui.voltage = 1",
        '@ui.on_change("voltage")',
        "def voltage(value):",
        '    open("keypad.txt", "a").write(f"voltage {value!r}\\n")',
        'open("keypad.txt", "w").write("ready\\n")',
        "bb3.run()"
    ]);

    await bb3.write('SCR:RUN "/Scripts/keypad.py"');
    await waitFor(() => readLines(bb3, "keypad.txt").includes("ready"));
    await sleep(500);
    // the first touch gives the field the focus, the second opens the keypad
    await touch(bb3, VOLTAGE);
    await touch(bb3, VOLTAGE);
    await enterOnKeypad(bb3, "5.51");
    await waitFor(() => readLines(bb3, "keypad.txt").length >= 2);
    assert.deepEqual(readLines(bb3, "keypad.txt"), ["ready", "voltage 5.51"]);

    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
});

test("script GUI: closed by BB3+, events without handlers", options, async bb3 => {
    writeScript(bb3, "closed.py", [
        "import bb3",
        'ui = bb3.gui.open("demo-script.res")',
        'log = open("closed.txt", "w", buffering=1)',
        'log.write("ready\\n")',
        "event = ui.wait_event(30)",
        'log.write(f"{event.type} {event.name}\\n")',
        "event = ui.wait_event(30)",
        'log.write(f"{event.type} {ui.is_open}\\n")'
    ]);

    await bb3.write('SCR:RUN "/Scripts/closed.py"');
    await waitFor(() => readLines(bb3, "closed.txt").includes("ready"));
    await sleep(500);
    await touch(bb3, START);
    // the main page in place of the GUI, not with a front panel button
    await bb3.write("DISP:HOM");
    await waitForIdle(bb3);
    assert.deepEqual(readLines(bb3, "closed.txt"), ["ready", "action start", "closed False"]);
});

// The main menu button takes the GUI off the screen and shows the main menu
// (the script was started over SCPI, not from the main menu), the script runs
// on in the background (no closed event); Scripts in the main menu shows the
// GUI again.
test("script GUI: the menu button runs the script in the background", options, async bb3 => {
    writeScript(bb3, "background.py", [
        "import bb3",
        'ui = bb3.gui.open("demo-script.res")',
        'log = open("background.txt", "w", buffering=1)',
        '@ui.on_action("start")',
        "def start():",
        '    log.write("action start\\n")',
        "@ui.on_closed",
        "def closed():",
        '    log.write("closed\\n")',
        'log.write("ready\\n")',
        "bb3.run()"
    ]);

    await bb3.write('SCR:RUN "/Scripts/background.py"');
    await waitFor(() => readLines(bb3, "background.txt").includes("ready"));
    await sleep(500);
    await touch(bb3, START);
    await waitFor(() => readLines(bb3, "background.txt").includes("action start"));

    await touchWindow(bb3, USER_SWITCH_1);
    await sleep(500);
    assert.equal(await activePage(bb3), PAGE.MAIN_MENU);
    assert.equal(await bb3.queryStr("SCR:RUN?"), "/Scripts/background.py");

    await touch(bb3, MENU_SCRIPTS);
    await touch(bb3, START);
    await waitFor(() => readLines(bb3, "background.txt").filter(line => line === "action start").length === 2);
    assert.deepEqual(readLines(bb3, "background.txt"), ["ready", "action start", "action start"]);

    // the end of the script: back on the Scripts page, which starts it again
    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
    await sleep(500);
    await touch(bb3, scriptsItem(0)); // background.py, before flow-error.app
    await waitFor(async () => (await bb3.queryStr("SCR:RUN?")) === "/Scripts/background.py");
    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
});

// A swipe up (to the main page) from a GUI started on the Scripts page leaves
// the GUI open on the main menu side, as the other pages opened from the main
// menu: the script runs on in the background (no closed event), the swipe down
// (and user switch 1) shows the GUI again. A swipe that is not finished leaves
// the GUI as it was.
test("script GUI: a swipe back to the main page runs the script in the background", options, async bb3 => {
    writeScript(bb3, "away.py", [
        "import bb3",
        'ui = bb3.gui.open("demo-script.res")',
        'log = open("away.txt", "w", buffering=1)',
        '@ui.on_action("start")',
        "def start():",
        '    log.write("action start\\n")',
        "@ui.on_closed",
        "def closed():",
        '    log.write("closed\\n")',
        'log.write("ready\\n")',
        "bb3.run()"
    ]);
    const startCount = () => readLines(bb3, "away.txt").filter(line => line === "action start").length;
    const scriptLog = () => debugLog(bb3, "script")
        .map(record => record.msg)
        .filter(msg => msg.startsWith("Script in the "));

    await bb3.write("DEBU:LOG:LEV 1");
    await openMainMenu(bb3);
    await touch(bb3, MENU_SCRIPTS);
    await touch(bb3, scriptsItem(0)); // away.py, before flow-error.app
    await waitFor(() => readLines(bb3, "away.txt").includes("ready"));
    await sleep(500);
    const guiPage = await activePage(bb3);
    assert.ok(guiPage < 0, "the page of the GUI");

    // 80 px in 2 s: the GUI comes back
    await drag(bb3, [600, 380], [600, 300], 2000);
    assert.equal(await activePage(bb3), guiPage);
    await touch(bb3, START);
    await waitFor(() => startCount() === 1);
    await waitFor(() => scriptLog().length === 2);
    assert.deepEqual(scriptLog(), ["Script in the background: away.py", "Script in the foreground: away.py"]);

    await drag(bb3, [600, 380], [600, 80]);
    assert.equal(await activePage(bb3), PAGE.MAIN);
    await sleep(500);
    assert.equal(await bb3.queryStr("SCR:RUN?"), "/Scripts/away.py");
    await waitFor(() => scriptLog().length === 3);
    assert.equal(scriptLog()[2], "Script in the background: away.py");

    await drag(bb3, [400, 100], [400, 400]);
    assert.equal(await activePage(bb3), guiPage);
    await touch(bb3, START);
    await waitFor(() => startCount() === 2);

    // user switch 1 shows it too
    await drag(bb3, [600, 380], [600, 80]);
    assert.equal(await activePage(bb3), PAGE.MAIN);
    await touchWindow(bb3, USER_SWITCH_1);
    await sleep(500);
    assert.equal(await activePage(bb3), guiPage);
    await touch(bb3, START);
    await waitFor(() => startCount() === 3);
    assert.deepEqual(readLines(bb3, "away.txt"), ["ready", "action start", "action start", "action start"]);
    await waitFor(() => scriptLog().length === 6);
    assert.deepEqual(scriptLog().slice(3), [
        "Script in the foreground: away.py",
        "Script in the background: away.py",
        "Script in the foreground: away.py"
    ]);

    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
});

// SCRipt:BACKground OFF: no swipe from the GUI.
test("script GUI: SCRipt:BACKground OFF, no swipe back from the GUI", options, async bb3 => {
    writeScript(bb3, "away.py", [
        "import bb3",
        'ui = bb3.gui.open("demo-script.res")',
        'bb3.scpi("SCR:BACK OFF")',
        'log = open("away.txt", "w", buffering=1)',
        '@ui.on_action("start")',
        "def start():",
        '    log.write("action start\\n")',
        'log.write("ready\\n")',
        "bb3.run()"
    ]);

    await openMainMenu(bb3);
    await touch(bb3, MENU_SCRIPTS);
    await touch(bb3, scriptsItem(0));
    await waitFor(() => readLines(bb3, "away.txt").includes("ready"));
    await sleep(500);
    const guiPage = await activePage(bb3);
    assert.ok(guiPage < 0, "the page of the GUI");

    await drag(bb3, [600, 380], [600, 80]);
    assert.equal(await activePage(bb3), guiPage);
    await touch(bb3, START);
    await waitFor(() => readLines(bb3, "away.txt").includes("action start"));

    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
});

// A script that sends SCRipt:BACKground OFF keeps its GUI on the screen: the
// main menu button only shows a message.
test("script GUI: SCRipt:BACKground OFF keeps the GUI", options, async bb3 => {
    writeScript(bb3, "foreground.py", [
        "import bb3",
        'ui = bb3.gui.open("demo-script.res")',
        'bb3.scpi("SCR:BACK OFF")',
        'log = open("foreground.txt", "w", buffering=1)',
        '@ui.on_action("start")',
        "def start():",
        '    log.write("action start\\n")',
        "@ui.on_closed",
        "def closed():",
        '    log.write("closed\\n")',
        'log.write("ready\\n")',
        "bb3.run()"
    ]);

    await bb3.write('SCR:RUN "/Scripts/foreground.py"');
    await waitFor(() => readLines(bb3, "foreground.txt").includes("ready"));
    assert.equal(await bb3.query("SCR:BACK?"), "0");
    await sleep(500);

    await touchWindow(bb3, USER_SWITCH_1);
    await sleep(1500); // the message goes
    await touch(bb3, START);
    await waitFor(() => readLines(bb3, "foreground.txt").includes("action start"));
    assert.deepEqual(readLines(bb3, "foreground.txt"), ["ready", "action start"]);

    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
    assert.equal(await bb3.query("SCR:BACK?"), "1");
});

// The Scripts page starts a script without GUI; its Stop button stops it.
test("Scripts page: starts a script, Stop", options, async bb3 => {
    writeScript(bb3, "a-counter.py", [
        "# Counts in the background",
        "import bb3",
        'open("counter.txt", "w").write("started\\n")',
        "while True:",
        "    bb3.sleep(0.1)"
    ]);

    await openMainMenu(bb3);
    await touch(bb3, MENU_SCRIPTS);
    await touch(bb3, scriptsItem(0)); // a-counter, before flow-error.app
    await waitFor(() => readLines(bb3, "counter.txt").includes("started"));
    assert.equal(await bb3.queryStr("SCR:RUN?"), "/Scripts/a-counter.py");

    // the running script without GUI: the touch only shows a message
    await touch(bb3, scriptsItem(0));
    await sleep(1500);
    await touch(bb3, scriptsStop(0));
    await waitForIdle(bb3);

    // the page lists the script again: it starts once more
    await touch(bb3, scriptsItem(0));
    await waitFor(async () => (await bb3.queryStr("SCR:RUN?")) === "/Scripts/a-counter.py");
    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
});

test("script GUI: the GUI closes with the script, a new run opens it again", options, async bb3 => {
    writeScript(bb3, "again.py", [
        "import bb3",
        'ui = bb3.gui.open("demo-script.res")',
        '@ui.on_action("start")',
        "def start():",
        '    open("again.txt", "a").write("start\\n")',
        'open("again.txt", "a").write("open\\n")',
        "bb3.run()"
    ]);

    for (let run = 1; run <= 2; run++) {
        await bb3.write('SCR:RUN "/Scripts/again.py"');
        await waitFor(() => readLines(bb3, "again.txt").filter(line => line === "open").length === run);
        await sleep(500);
        await touch(bb3, START);
        await waitFor(() => readLines(bb3, "again.txt").filter(line => line === "start").length === run);
        await bb3.write("SCR:STOP");
        await waitForIdle(bb3);
    }
    // no page of the GUI is left: Start is no longer there
    await touch(bb3, START);
    await sleep(500);
    assert.equal(readLines(bb3, "again.txt").filter(line => line === "start").length, 2);
});

// A GUI with flow (tests/scripts/demo-flow): the flow reads and writes the
// native variable level (0 - 10) of the script, Apply calls the native action
// apply of the script, Double the action double with flow (level * 2).
test("script GUI with flow: native variables and actions in the flow", options, async bb3 => {
    const APPLY = [124, 424];
    const DOUBLE = [348, 424];

    fs.copyFileSync(path.join(DIR, "..", "scripts", "demo-flow", "demo-flow.res"), path.join(scriptsFolder(bb3.sim.stateDir), "demo-flow.res"));
    writeScript(bb3, "flow.py", [
        "import bb3",
        'ui = bb3.gui.open("demo-flow.res")',
        "ui.level = 3",
        'log = open("flow.txt", "w", buffering=1)',
        '@ui.on_action("apply")',
        "def apply():",
        '    log.write(f"apply {ui.level}\\n")',
        '@ui.on_change("level")',
        "def level(value):",
        '    log.write(f"level {value}\\n")',
        'log.write("ready\\n")',
        "bb3.run()"
    ]);

    await bb3.write('SCR:RUN "/Scripts/flow.py"');
    await waitFor(() => readLines(bb3, "flow.txt").includes("ready"));
    await sleep(500);
    await touch(bb3, APPLY);
    await touch(bb3, DOUBLE);
    await touch(bb3, DOUBLE);
    await waitFor(() => readLines(bb3, "flow.txt").length >= 4);
    assert.deepEqual(readLines(bb3, "flow.txt"), ["ready", "apply 3", "level 6", "level 10"]);

    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
});
