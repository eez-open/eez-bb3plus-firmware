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

// The Python script plugin (src/script-plugins/python): .py scripts run in a
// Python helper process with the bb3 package. The scripts of the tests write
// what they found to files next to them (their current folder).

import assert from "node:assert/strict";
import { execFile } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";
import { promisify } from "node:util";

import { config, test } from "../lib/bb3test.mjs";

const options = {
    slots: { 1: "demo-psu" },
    simOnly: true,
    beforeStart: stateDir => fs.mkdirSync(scriptsFolder(stateDir), { recursive: true })
};

function scriptsFolder(stateDir) {
    return path.join(stateDir, "storage", "Scripts");
}

// writes /Scripts/<name>
function writeScript(bb3, name, lines) {
    fs.writeFileSync(path.join(scriptsFolder(bb3.sim.stateDir), name), lines.join("\n") + "\n");
}

// a file the script wrote, null if not there (yet)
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

async function runScript(bb3, name) {
    await bb3.write(`SCR:RUN "/Scripts/${name}"`);
    await waitForIdle(bb3);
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
// category whose message starts with the text, returns it
async function waitForLog(bb3, category, text) {
    let found;
    await waitFor(() => (found = debugLog(bb3, category).find(record => record.msg.startsWith(text))) !== undefined);
    return found;
}

function errorEvents(bb3) {
    return debugLog(bb3, "event").filter(record => record.sev === "error");
}

function samePath(a, b) {
    const normalize = p => (process.platform === "win32" ? path.resolve(p).toLowerCase() : path.resolve(p));
    return normalize(a) === normalize(b);
}

// a process with the ID exists
function processExists(pid) {
    try {
        process.kill(pid, 0);
        return true;
    } catch (err) {
        return err.code === "EPERM";
    }
}

test("python plugin: SCPI round trip, output in the debug log", options, async bb3 => {
    await bb3.write("DEBU:LOG:LEV 1");
    writeScript(bb3, "run.py", [
        "import json, os, sys",
        "import bb3",
        "result = {}",
        'result["idn"] = bb3.scpi("*IDN?")',
        'bb3.scpi("INST CH1")',
        'result["none"] = bb3.scpi("VOLT 3")',
        'result["volt"] = bb3.scpi("VOLT?")',
        'result["volt_raw"] = bb3.scpi("VOLT?", raw=True)',
        "try:",
        '    bb3.scpi("FOO:BAR")',
        "except bb3.ScpiError as e:",
        '    result["error"] = [e.code, e.text, e.command, str(e)]',
        'result["queue"] = bb3.scpi("SYST:ERR?")',
        'result["cwd"] = os.getcwd()',
        'result["argv0"] = sys.argv[0]',
        'result["name"] = __name__',
        'print("hello from python")',
        'print("unicode \\u00fc \\u2713")',
        'sys.stderr.write("to stderr\\n")',
        'bb3.log("a warning", "warning")',
        'with open("run.json", "w") as f:',
        "    json.dump(result, f)"
    ]);

    await runScript(bb3, "run.py");

    const result = JSON.parse(readFile(bb3, "run.json"));
    assert.match(result.idn, /^Envox,EEZ BB3\+/);
    assert.equal(result.none, null);
    assert.equal(result.volt, 3);
    assert.match(result.volt_raw, /^3(\.0*)?$/);
    assert.deepEqual(result.error, [-113, "Undefined header;FOO:BAR", "FOO:BAR", '-113,"Undefined header;FOO:BAR" (FOO:BAR)']);
    // the error was taken from the queue
    assert.equal(result.queue, '0,"No error"');
    assert.ok(samePath(result.cwd, scriptsFolder(bb3.sim.stateDir)), result.cwd);
    assert.ok(samePath(result.argv0, path.join(scriptsFolder(bb3.sim.stateDir), "run.py")), result.argv0);
    assert.equal(result.name, "__main__");

    // the script's commands set the module, its errors stay in its context
    await bb3.write("INST CH1");
    assert.equal(parseFloat(await bb3.query("VOLT?")), 3);
    assert.deepEqual(await bb3.errors(), []);

    await waitForLog(bb3, "script", "Script ended: run.py");
    const records = debugLog(bb3, "script");
    const has = (sev, msg) => records.some(record => (record.sev ?? "debug") === sev && record.msg === msg);
    assert.ok(has("info", "Script started: run.py (Python)"), JSON.stringify(records));
    assert.ok(has("info", "run.py: hello from python"), JSON.stringify(records));
    assert.ok(has("info", "run.py: unicode ü ✓"), JSON.stringify(records));
    assert.ok(has("warning", "run.py: to stderr"), JSON.stringify(records));
    assert.ok(has("warning", "run.py: a warning"), JSON.stringify(records));
    assert.deepEqual(errorEvents(bb3), []);
});

test("python plugin: an error of the script, with its line", options, async bb3 => {
    await bb3.write("DEBU:LOG:LEV 1");

    writeScript(bb3, "error.py", ["import bb3", "x = 1", "y = x / 0"]);
    await runScript(bb3, "error.py");
    const error = await waitForLog(bb3, "script", "Script error: error.py");
    assert.equal(error.sev, "error");
    assert.equal(error.msg, "Script error: error.py: ZeroDivisionError: division by zero (line 3)");
    const traceback = debugLog(bb3, "script").find(record => record.msg.startsWith("error.py: Traceback"));
    assert.ok(traceback, "no traceback");
    assert.match(traceback.msg, /error\.py", line 3/);
    // without the frames of the runner and runpy
    assert.doesNotMatch(traceback.msg, /runner\.py|runpy|_pipe\.py/);
    await waitFor(() => errorEvents(bb3).length === 1);
    assert.equal(errorEvents(bb3)[0].msg, "Script error: ZeroDivisionError: division by zero (line 3)");

    // an uncaught SCPI error; the line of the script, not of the bb3 package
    writeScript(bb3, "scpi_error.py", ["import bb3", 'bb3.scpi("FOO:BAR")']);
    await runScript(bb3, "scpi_error.py");
    const scpiError = await waitForLog(bb3, "script", "Script error: scpi_error.py");
    assert.equal(scpiError.msg, 'Script error: scpi_error.py: bb3.ScpiError: -113,"Undefined header;FOO:BAR" (FOO:BAR) (line 2)');

    writeScript(bb3, "syntax.py", ["import bb3", "x = (1,"]);
    await runScript(bb3, "syntax.py");
    const syntaxError = await waitForLog(bb3, "script", "Script error: syntax.py");
    assert.match(syntaxError.msg, /^Script error: syntax\.py: SyntaxError: .* \(line 2\)$/);

    // a script in a module of its folder
    writeScript(bb3, "helper.py", ["def fail():", "    raise ValueError('bad value')"]);
    writeScript(bb3, "uses_helper.py", ["import helper", "helper.fail()"]);
    await runScript(bb3, "uses_helper.py");
    const helperError = await waitForLog(bb3, "script", "Script error: uses_helper.py");
    assert.equal(helperError.msg, "Script error: uses_helper.py: ValueError: bad value (helper.py line 2)");
});

test("python plugin: SCRipt:STOP during bb3.sleep, the cleanup runs", options, async bb3 => {
    await bb3.write("DEBU:LOG:LEV 1");
    writeScript(bb3, "stop.py", [
        "import bb3",
        'bb3.scpi("INST CH1")',
        'log = open("stop.txt", "w", buffering=1)',
        "try:",
        '    log.write("running\\n")',
        "    bb3.sleep(60)",
        '    log.write("not stopped\\n")',
        "except KeyboardInterrupt:",
        '    log.write("KeyboardInterrupt\\n")',
        "    raise",
        "finally:",
        '    bb3.scpi("VOLT 1.5")',
        "    bb3.sleep(0.1)",
        '    log.write("cleanup\\n")'
    ]);

    await bb3.write('SCR:RUN "/Scripts/stop.py"');
    await waitFor(() => readLines(bb3, "stop.txt").includes("running"));
    const start = Date.now();
    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
    assert.ok(Date.now() - start < 1500, `the stop took ${Date.now() - start} ms`);

    assert.deepEqual(readLines(bb3, "stop.txt"), ["running", "KeyboardInterrupt", "cleanup"]);
    await bb3.write("INST CH1");
    assert.equal(parseFloat(await bb3.query("VOLT?")), 1.5);

    await waitForLog(bb3, "script", "Script stopped: stop.py");
    assert.deepEqual(errorEvents(bb3), []);
    assert.deepEqual(await bb3.errors(), []);
});

test("python plugin: the stop of a busy script, of time.sleep, of a script that ignores it", options, async bb3 => {
    await bb3.write("DEBU:LOG:LEV 1");

    // a loop without calls of the bb3 package
    writeScript(bb3, "loop.py", [
        'log = open("loop.txt", "w", buffering=1)',
        "try:",
        '    log.write("running\\n")',
        "    while True:",
        "        pass",
        "finally:",
        '    log.write("cleanup\\n")'
    ]);
    // a blocking system call
    writeScript(bb3, "tsleep.py", [
        "import time",
        'log = open("tsleep.txt", "w", buffering=1)',
        "try:",
        '    log.write("running\\n")',
        "    time.sleep(60)",
        "finally:",
        '    log.write("cleanup\\n")'
    ]);
    for (const name of ["loop", "tsleep"]) {
        await bb3.write(`SCR:RUN "/Scripts/${name}.py"`);
        await waitFor(() => readLines(bb3, `${name}.txt`).includes("running"));
        const start = Date.now();
        await bb3.write("SCR:STOP");
        await waitForIdle(bb3);
        assert.ok(Date.now() - start < 1500, `${name}: the stop took ${Date.now() - start} ms`);
        assert.deepEqual(readLines(bb3, `${name}.txt`), ["running", "cleanup"], name);
    }

    // killed 2 s after the stop
    writeScript(bb3, "ignore.py", [
        "import time",
        'open("ignore.txt", "w").write("running\\n")',
        "while True:",
        "    try:",
        "        time.sleep(10)",
        "    except KeyboardInterrupt:",
        "        pass"
    ]);
    await bb3.write('SCR:RUN "/Scripts/ignore.py"');
    await waitFor(() => readLines(bb3, "ignore.txt").includes("running"));
    const start = Date.now();
    await bb3.write("SCR:STOP");
    await waitForIdle(bb3, 6000);
    const elapsed = Date.now() - start;
    assert.ok(elapsed >= 1900 && elapsed < 4000, `the kill came after ${elapsed} ms`);
    const killed = await waitForLog(bb3, "script", "ignore.py: Python didn't stop");
    assert.equal(killed.sev, "warning");

    assert.deepEqual(errorEvents(bb3), []);
});

test("python plugin: the processes a script started end with it", options, async bb3 => {
    writeScript(bb3, "child.py", [
        "import subprocess, sys",
        'child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])',
        'open("child.txt", "w").write(str(child.pid))'
    ]);
    await runScript(bb3, "child.py");
    const pid = parseInt(readFile(bb3, "child.txt"));
    assert.ok(pid > 0);
    await waitFor(() => !processExists(pid), 3000);
});

test("python plugin: exit codes and a crash of Python", options, async bb3 => {
    await bb3.write("DEBU:LOG:LEV 1");

    const cases = [
        ["exit0.py", ["import sys", "sys.exit(0)"], null],
        ["exit2.py", ["import sys", "sys.exit(2)"], "Exit code 2"],
        ["exitmsg.py", ["import sys", 'sys.exit("bad configuration")'], "bad configuration"],
        ["crash.py", ["import os", "os._exit(3)"], "Python exited with code 3"]
    ];
    for (const [name, lines, error] of cases) {
        writeScript(bb3, name, lines);
        await runScript(bb3, name);
        await waitForLog(bb3, "script", `Script ended: ${name}`);
        const errors = debugLog(bb3, "script").filter(record => record.msg.startsWith(`Script error: ${name}:`));
        assert.deepEqual(
            errors.map(record => record.msg),
            error ? [`Script error: ${name}: ${error}`] : [],
            name
        );
    }
});

test("python plugin: scripts one after the other, one at a time", options, async bb3 => {
    writeScript(bb3, "first.py", ["import bb3", 'open("first.txt", "a").write("run\\n")']);
    writeScript(bb3, "second.py", ["import bb3", 'open("second.txt", "a").write("run\\n")']);
    writeScript(bb3, "wait.py", ["import bb3", 'open("wait.txt", "w").write("running\\n")', "bb3.run()"]);

    await runScript(bb3, "first.py");
    await runScript(bb3, "second.py");
    await runScript(bb3, "first.py");
    assert.deepEqual(readLines(bb3, "first.txt"), ["run", "run"]);
    assert.deepEqual(readLines(bb3, "second.txt"), ["run"]);

    await bb3.write('SCR:RUN "/Scripts/wait.py"');
    await waitFor(() => readLines(bb3, "wait.txt").includes("running"));
    await bb3.expectError('SCR:RUN "/Scripts/first.py"', 770);
    await bb3.write("SCR:STOP");
    await waitForIdle(bb3);
    assert.deepEqual(readLines(bb3, "first.txt"), ["run", "run"]);
});

test("python plugin: Python not found", { ...options, env: { EEZ_BB3_PYTHON: "no-such-python-3" } }, async bb3 => {
    await bb3.write("DEBU:LOG:LEV 1");
    writeScript(bb3, "any.py", ["import bb3"]);
    await runScript(bb3, "any.py");
    const error = await waitForLog(bb3, "script", "Script error: any.py");
    assert.match(error.msg, /^Script error: any\.py: Can't start no-such-python-3: /);
});

test("python plugin: the shutdown ends a script that ignores the stop", options, async bb3 => {
    writeScript(bb3, "ignore.py", [
        "import time",
        'open("ignore.txt", "w").write("running\\n")',
        "while True:",
        "    try:",
        "        time.sleep(10)",
        "    except KeyboardInterrupt:",
        "        pass"
    ]);
    await bb3.write('SCR:RUN "/Scripts/ignore.py"');
    await waitFor(() => readLines(bb3, "ignore.txt").includes("running"));

    // SIMulator:EXIT; the simulator would be killed after the timeout
    const start = Date.now();
    await bb3.sim.stop(bb3, 8000);
    assert.ok(Date.now() - start < 6000, `the simulator took ${Date.now() - start} ms to exit`);
});

// The bb3 package in a script run on a PC, over the SCPI port.
test("python plugin: a script on a PC, over the SCPI port", options, async bb3 => {
    const lib = path.join(config.simDir, "script-python");
    const python = process.platform === "win32" ? path.join(config.simDir, "python", "python.exe") : "python3";
    const script = path.join(bb3.sim.stateDir, "pc.py");
    fs.writeFileSync(
        script,
        [
            "import json, os, sys",
            // the embeddable Python of Windows doesn't read PYTHONPATH
            'sys.path.insert(0, os.environ["BB3_LIB"])',
            "import bb3",
            'bb3.connect(os.environ["BB3_TEST_ADDRESS"])',
            "result = {}",
            'result["idn"] = bb3.scpi("*IDN?")',
            'bb3.scpi("INST CH1")',
            'result["none"] = bb3.scpi("VOLT 2.5")',
            'result["volt"] = bb3.scpi("VOLT?")',
            "try:",
            '    bb3.scpi("FOO:BAR")',
            "except bb3.ScpiError as e:",
            '    result["error"] = [e.code, e.text]',
            "try:",
            '    bb3.scpi("FOO:BAR?")',
            "except bb3.ScpiError as e:",
            '    result["query_error"] = e.code',
            'result["queue"] = bb3.scpi("SYST:ERR?")',
            "print(json.dumps(result))"
        ].join("\n") + "\n"
    );

    const { stdout } = await promisify(execFile)(python, ["-B", script], {
        env: { ...process.env, BB3_LIB: lib, BB3_TEST_ADDRESS: `${bb3.host}:${bb3.port}` },
        timeout: 30000
    });
    const result = JSON.parse(stdout);
    assert.match(result.idn, /^Envox,EEZ BB3\+/);
    assert.equal(result.none, null);
    assert.equal(result.volt, 2.5);
    assert.deepEqual(result.error, [-113, "Undefined header;FOO:BAR"]);
    assert.equal(result.query_error, -113);
    assert.equal(result.queue, '0,"No error"');

    await bb3.write("INST CH1");
    assert.equal(parseFloat(await bb3.query("VOLT?")), 2.5);
});
