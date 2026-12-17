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

// Apps (.app files built by EEZ Studio from an "applet" project with EEZ Flow):
// the example scripts/demo-eezflow-script runs on the Demo PSU in slot 1. It reads and
// sets the module over SCPI from its flow, its pages use the styles, fonts and
// colors of src/bb3-plus-shared.eez-project. The small apps of tests/apps
// have errors in their flows. The tests use the built .app files of the
// repository, rebuild them in EEZ Studio after a change of a project.

import assert from "node:assert/strict";
import fs from "node:fs";
import net from "node:net";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { REPO_ROOT, test } from "../lib/bb3test.mjs";
import {
    KEYPAD_OK,
    MENU_SCRIPTS,
    PAGE,
    USER_SWITCH_1,
    activePage,
    drag,
    enterOnKeypad,
    openMainMenu,
    scriptsItem,
    touch,
    touchWindow,
    waitForGui,
    waitForPage
} from "../lib/gui.mjs";

const APPS = [
    path.join(REPO_ROOT, "scripts", "demo-eezflow-script", "demo-eezflow-script.app"),
    path.join(REPO_ROOT, "tests", "apps", "flow-error", "flow-error.app"),
    path.join(REPO_ROOT, "tests", "apps", "widget-error", "widget-error.app")
];
const APP_PATH = "/Scripts/demo-eezflow-script.app";

const options = {
    slots: { 1: "demo-psu" },
    simOnly: true,
    beforeStart: stateDir => {
        const scripts = path.join(stateDir, "storage", "Scripts");
        fs.mkdirSync(scripts, { recursive: true });
        for (const app of APPS) {
            fs.copyFileSync(app, path.join(scripts, path.basename(app)));
        }
    }
};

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

// display coordinates of the demo app
const MAIN_ABOUT = [572, 40];
const MAIN_EXIT = [716, 40];
const MAIN_VOLTAGE_SET = [350, 176]; // opens the keypad
const MAIN_MINUS = [550, 176];
const MAIN_PLUS = [706, 176];
const MAIN_OUTPUT = [350, 336];
const ABOUT_BACK = [716, 40];

async function channelQuery(bb3, query) {
    await bb3.write("INST CH1");
    return bb3.query(query);
}

// runs the app after the start of the GUI and waits until its flow has read
// the module
async function runApp(bb3) {
    await waitForGui(bb3);
    await bb3.write(`SCR:RUN "${APP_PATH}"`);
    await sleep(1000);
    assert.equal(await bb3.queryStr("SCR:RUN?"), APP_PATH);
}

test("app: runs, the flow sets the module over SCPI, Exit stops it", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("VOLT 5");
    await runApp(bb3);

    await touch(bb3, MAIN_PLUS);
    assert.equal(parseFloat(await channelQuery(bb3, "VOLT?")), 6);
    await touch(bb3, MAIN_MINUS);
    await touch(bb3, MAIN_MINUS);
    assert.equal(parseFloat(await channelQuery(bb3, "VOLT?")), 4);

    await touch(bb3, MAIN_OUTPUT);
    assert.equal(await channelQuery(bb3, "OUTP?"), "1");
    await touch(bb3, MAIN_OUTPUT);
    assert.equal(await channelQuery(bb3, "OUTP?"), "0");

    // the ShowKeypad component
    await touch(bb3, MAIN_VOLTAGE_SET);
    await enterOnKeypad(bb3, "7.5");
    assert.equal(parseFloat(await channelQuery(bb3, "VOLT?")), 7.5);

    // the ShowPage component, to the second page of the app and back
    await touch(bb3, MAIN_ABOUT);
    await touch(bb3, ABOUT_BACK);
    await touch(bb3, MAIN_PLUS);
    assert.equal(parseFloat(await channelQuery(bb3, "VOLT?")), 8.5);
    assert.equal(await bb3.queryStr("SCR:RUN?"), APP_PATH);

    // the End component stops the app
    await touch(bb3, MAIN_EXIT);
    assert.equal(await bb3.queryStr("SCR:RUN?"), "");
    assert.deepEqual(await bb3.errors(), []);
});

test("app: SCRipt:STOP, run again, already running, missing file", options, async bb3 => {
    await runApp(bb3);
    await bb3.expectError(`SCR:RUN "${APP_PATH}"`, 770); // already running
    await bb3.write("SCR:STOP");
    await sleep(500);
    assert.equal(await bb3.queryStr("SCR:RUN?"), "");

    await bb3.write(`SCR:RUN "${APP_PATH}"`);
    await sleep(1000);
    assert.equal(await bb3.queryStr("SCR:RUN?"), APP_PATH);
    await bb3.write("SCR:STOP");
    await sleep(500);
    assert.equal(await bb3.queryStr("SCR:RUN?"), "");

    await bb3.expectError('SCR:RUN "/Scripts/missing.app"', -256);
    assert.equal(await bb3.queryStr("SCR:RUN?"), "");
    // no script language plugin for the file extension
    await bb3.expectError('SCR:RUN "/Scripts/hello.lua"', 771);
});

test("app: the cancelled keypad leaves the voltage", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("VOLT 3");
    await runApp(bb3);
    await touch(bb3, MAIN_VOLTAGE_SET);
    await touch(bb3, [KEYPAD_OK[0] - 188, KEYPAD_OK[1]]); // Cancel
    await touch(bb3, MAIN_PLUS);
    assert.equal(parseFloat(await channelQuery(bb3, "VOLT?")), 4);
    await bb3.write("SCR:STOP");
});

// The flow debugger of EEZ Studio (Run or Debug of the project) connects to the
// debugger port. It sees only the flows of the app: not the flows of the BB3+
// GUI and of the modules, they also keep running while the debugger pauses.
test("app: the flow debugger sees only the flows of the app", options, async bb3 => {
    const socket = net.connect(bb3.sim.debuggerPort, "127.0.0.1");
    await new Promise((resolve, reject) => {
        socket.once("connect", resolve);
        socket.once("error", reject);
    });
    let received = "";
    socket.on("data", data => {
        received += data.toString("latin1");
    });
    const messages = () => received.split("\n").filter(line => line).map(line => line.split("\t"));

    try {
        await sleep(1000);
        // the connection pauses: STATE_CHANGED PAUSED, nothing of the BB3+
        // GUI or of the modules
        assert.deepEqual(messages(), [["0", "1"]]);

        // resume (Run), then start the app
        socket.write("0\n");
        await runApp(bb3);
        await sleep(1000);

        const all = messages();
        const types = all.map(message => parseInt(message[0]));

        // GLOBAL_VARIABLE_INIT: the five global variables of the app
        assert.deepEqual(all.filter(message => message[0] === "3").map(message => message[1]), ["0", "1", "2", "3", "4"]);

        // FLOW_STATE_CREATED: the main page of the app (flow 0), the app has
        // two flows (main, about)
        const created = all.filter(message => message[0] === "7");
        assert.ok(created.length >= 1);
        for (const message of created) {
            assert.ok(parseInt(message[2]) < 2, `flow index ${message[2]}`);
        }

        // LOG: the SCPI of the app flow
        assert.ok(all.some(message => message[0] === "11" && message.slice(4).join("\t").includes("SYST:SLOT:MOD? 1")));

        // ADD_TO_QUEUE: the measure loop runs
        assert.ok(types.filter(type => type === 1).length > 4);

        // the page of the app with its own page id (1: main), on to about (2)
        await touch(bb3, MAIN_ABOUT);
        const pages = messages().filter(message => message[0] === "12").map(message => message[1]);
        assert.deepEqual(pages.slice(-1), ["2"]);
        await touch(bb3, ABOUT_BACK);
        assert.deepEqual(messages().filter(message => message[0] === "12").map(message => message[1]).slice(-1), ["1"]);

        // the end of the app: STATE_CHANGED STOPPED, then nothing more
        const count = messages().length;
        await touch(bb3, MAIN_EXIT);
        assert.equal(await bb3.queryStr("SCR:RUN?"), "");
        const after = messages().slice(count);
        assert.deepEqual(after.filter(message => message[0] === "0"), [["0", "3"]]);
        const stopped = after.findIndex(message => message[0] === "0");
        await sleep(1000);
        assert.equal(messages().length, count + stopped + 1);
    } finally {
        socket.destroy();
    }
});

// The breakpoints of the debugger are in the flows of the app.
test("app: a breakpoint pauses the flow of the app", options, async bb3 => {
    const socket = net.connect(bb3.sim.debuggerPort, "127.0.0.1");
    await new Promise((resolve, reject) => {
        socket.once("connect", resolve);
        socket.once("error", reject);
    });
    let received = "";
    socket.on("data", data => {
        received += data.toString("latin1");
    });
    const messages = () => received.split("\n").filter(line => line).map(line => line.split("\t"));

    try {
        await sleep(500);
        socket.write("0\n"); // resume
        await runApp(bb3);

        // the component of the SetVariable "updates + 1" in the measure loop:
        // the target of the ADD_TO_QUEUE messages that come most often
        const counts = new Map();
        for (const message of messages().filter(message => message[0] === "1")) {
            counts.set(message[4], (counts.get(message[4]) ?? 0) + 1);
        }
        assert.ok(counts.size > 0);
        const componentIndex = [...counts.entries()].sort((a, b) => b[1] - a[1])[0][0];

        // ADD_BREAKPOINT flow 0
        socket.write(`3\t0\t${componentIndex}\n`);
        await sleep(1000);
        assert.deepEqual(messages().filter(message => message[0] === "0").slice(-1), [["0", "1"]]); // PAUSED

        // the app flow is paused: the module isn't measured any more, but the
        // BB3+ GUI and SCPI still work
        const before = messages().filter(message => message[0] === "1").length;
        await sleep(1000);
        assert.equal(messages().filter(message => message[0] === "1").length, before);
        assert.equal(await bb3.queryStr("SCR:RUN?"), APP_PATH);

        // REMOVE_BREAKPOINT, resume: the loop runs again
        socket.write(`4\t0\t${componentIndex}\n`);
        socket.write("0\n");
        await sleep(1000);
        assert.ok(messages().filter(message => message[0] === "1").length > before);
    } finally {
        socket.destroy();
        await bb3.write("SCR:STOP");
    }
});

// An uncaught error in the flow of an app stops the app. The error goes to the
// debug log and to the event queue (a toast). An error in the expression of a
// widget comes in every frame until the app is stopped, it is reported once.
for (const [name, message] of [
    ["flow-error", "test error"],
    ["widget-error", ""]
]) {
    test(`app: the error of ${name} stops the app and is reported`, options, async bb3 => {
        await bb3.write("DEBU:LOG:LEV 1");
        await waitForGui(bb3);
        await bb3.write(`SCR:RUN "/Scripts/${name}.app"`);
        await sleep(1500);
        assert.equal(await bb3.queryStr("SCR:RUN?"), "");

        // the debug log is written in the background
        let errors = [];
        for (let i = 0; i < 20 && errors.length === 0; i++) {
            await sleep(250);
            errors = debugLog(bb3, "flow").filter(record => record.sev === "error");
        }
        assert.equal(errors.length, 1, JSON.stringify(errors));
        assert.ok(errors[0].msg.startsWith(`App error: ${name}.app: ${message}`), errors[0].msg);
        const events = debugLog(bb3, "event").filter(record => record.sev === "error");
        assert.equal(events.length, 1, JSON.stringify(events));
        assert.ok(events[0].msg.startsWith(`App error: ${message}`), events[0].msg);

        // the demo app still runs after it
        await runApp(bb3);
        await bb3.write("SCR:STOP");
    });
}

// Scripts in the main menu starts the app of a file in the Scripts folder.
// The main menu button takes the app into the background (back to the main
// menu it was opened from, the app keeps running); Scripts in the main menu
// shows its page again.
test("app: the Scripts page starts the app, it runs on in the background", options, async bb3 => {
    await bb3.write("DEBU:LOG:LEV 1");
    await bb3.write("INST CH1");
    await bb3.write("VOLT 5");
    await openMainMenu(bb3);
    await touch(bb3, MENU_SCRIPTS);
    await touch(bb3, scriptsItem(0)); // demo-eezflow-script, the first by name
    await sleep(1000);
    assert.equal(await bb3.queryStr("SCR:RUN?"), APP_PATH);

    // one page back to the Scripts page, the app runs on, then to the main menu
    await touchWindow(bb3, USER_SWITCH_1);
    assert.equal(await activePage(bb3), PAGE.SCRIPTS);
    assert.equal(await bb3.queryStr("SCR:RUN?"), APP_PATH);
    await touchWindow(bb3, USER_SWITCH_1);
    assert.equal(await activePage(bb3), PAGE.MAIN_MENU);
    assert.equal(await bb3.queryStr("SCR:RUN?"), APP_PATH);
    assert.ok(debugLog(bb3, "script").some(record => record.msg === "Script in the background: demo-eezflow-script.app"));

    // back with Scripts in the main menu
    await touch(bb3, MENU_SCRIPTS);
    await touch(bb3, MAIN_PLUS);
    assert.equal(parseFloat(await channelQuery(bb3, "VOLT?")), 6);

    // in the background again and back
    await touchWindow(bb3, USER_SWITCH_1);
    assert.equal(await activePage(bb3), PAGE.SCRIPTS);
    await touchWindow(bb3, USER_SWITCH_1);
    await touch(bb3, MENU_SCRIPTS);
    await touch(bb3, MAIN_PLUS);
    assert.equal(parseFloat(await channelQuery(bb3, "VOLT?")), 7);

    // Exit of the app: back on the Scripts page, which starts the app again
    await touch(bb3, MAIN_EXIT);
    await sleep(500);
    assert.equal(await bb3.queryStr("SCR:RUN?"), "");
    await touch(bb3, scriptsItem(0));
    await sleep(1000);
    assert.equal(await bb3.queryStr("SCR:RUN?"), APP_PATH);
    await bb3.write("SCR:STOP");
});

// A swipe up from the app started on the Scripts page goes to the main page,
// the app runs on in the background; the swipe down shows the app again. A
// swipe that is not finished leaves the app.
test("app: a swipe back to the main page runs the app in the background", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("VOLT 5");
    await openMainMenu(bb3);
    await touch(bb3, MENU_SCRIPTS);
    await touch(bb3, scriptsItem(0)); // demo-eezflow-script, the first by name
    await sleep(1000);
    assert.equal(await bb3.queryStr("SCR:RUN?"), APP_PATH);
    const appPage = await activePage(bb3);
    assert.ok(appPage < 0, "the page of the app");

    // 80 px in 2 s: the app comes back
    await drag(bb3, [600, 420], [600, 340], 2000);
    assert.equal(await activePage(bb3), appPage);

    await drag(bb3, [600, 420], [600, 120]);
    assert.equal(await activePage(bb3), PAGE.MAIN);
    assert.equal(await bb3.queryStr("SCR:RUN?"), APP_PATH);

    await drag(bb3, [400, 100], [400, 400]);
    assert.equal(await activePage(bb3), appPage);
    await touch(bb3, MAIN_PLUS);
    assert.equal(parseFloat(await channelQuery(bb3, "VOLT?")), 6);
    await bb3.write("SCR:STOP");
});

// An app started over SCPI from the main page: its end goes back to the main
// page.
test("app: started over SCPI, its end goes back to the main page", options, async bb3 => {
    await runApp(bb3);
    await touch(bb3, MAIN_EXIT);
    await sleep(500);
    assert.equal(await bb3.queryStr("SCR:RUN?"), "");
    await waitForPage(bb3, page => page === PAGE.MAIN, "the main page");
    await touchWindow(bb3, USER_SWITCH_1);
    await touch(bb3, MENU_SCRIPTS);
    await touch(bb3, scriptsItem(0));
    await sleep(1000);
    assert.equal(await bb3.queryStr("SCR:RUN?"), APP_PATH);
    await bb3.write("SCR:STOP");
});

// SCRipt:BACKground OFF: the main menu button leaves the page of the app
// shown (a message tells why); ON again when the next script starts.
test("app: SCRipt:BACKground OFF keeps the page of the app", options, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("VOLT 5");
    assert.equal(await bb3.query("SCR:BACK?"), "1");
    await assert.rejects(bb3.write("SCR:BACK OFF"), /-200/); // no script runs

    await runApp(bb3);
    await bb3.write("SCR:BACK OFF");
    assert.equal(await bb3.query("SCR:BACK?"), "0");
    await touchWindow(bb3, USER_SWITCH_1);
    await sleep(3000); // the message goes
    await touch(bb3, MAIN_PLUS);
    assert.equal(parseFloat(await channelQuery(bb3, "VOLT?")), 6);
    assert.equal(await bb3.queryStr("SCR:RUN?"), APP_PATH);

    await bb3.write("SCR:STOP");
    await sleep(500);
    assert.equal(await bb3.query("SCR:BACK?"), "1");
    await runApp(bb3);
    assert.equal(await bb3.query("SCR:BACK?"), "1");
    await bb3.write("SCR:STOP");
});
