#!/usr/bin/env node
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

// Runs the BB3+ system tests, see tests/README.md.
//
//     node tests/run.mjs [options] [unit] [system] [packaging] [file or folder ...]
//
// Without arguments it runs the unit tests (tests/unit) and every *.test.mjs
// in tests/system. The tests run with
// node:test (`node --test`); the options reach them in the environment
// (BB3_TEST_*, lib/bb3test.mjs).

import { spawnSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";

import { REPO_ROOT, config, newRunDir } from "./lib/bb3test.mjs";
import { copySimulator } from "./lib/simulator.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));

const USAGE = `usage: node tests/run.mjs [options] [unit] [system] [packaging] [file or folder ...]

  unit                 the unit tests (tests/unit, built with CMake)
  system               all the system tests (tests/system)
  packaging            the tests of the packages (tests/packaging)
  file or folder       system test files (*.test.mjs)
  without arguments: the unit and the system tests (only the system tests
  with --target hw)

  -k, --grep PATTERN   only the tests whose name matches PATTERN (a regular
                       expression, can be repeated)
  --target sim|hw      run on the simulator (default) or on a real BB3+
  --sim-dir PATH       simulator build folder with the executable and the
                       module libraries (default src/simulator/build/win64/Debug,
                       build/linux, build/macos)
  --show               show the simulator windows
  --hw-host HOST       host name or address of the real BB3+ (default bb3plus)
  --hw-port PORT       SCPI port of the real BB3+ (default 5025)
  -j, --jobs N         test files run at the same time (default: the number of
                       CPUs; always 1 with --target hw)
  -h, --help           this text
`;

let options;
let positionals;
try {
    ({ values: options, positionals } = parseArgs({
        allowPositionals: true,
        options: {
            grep: { type: "string", short: "k", multiple: true },
            target: { type: "string", default: "sim" },
            "sim-dir": { type: "string" },
            show: { type: "boolean" },
            "hw-host": { type: "string" },
            "hw-port": { type: "string" },
            jobs: { type: "string", short: "j" },
            help: { type: "boolean", short: "h" },
        },
    }));
} catch (err) {
    process.stderr.write(`${err.message}\n\n${USAGE}`);
    process.exit(2);
}

if (options.help) {
    process.stdout.write(USAGE);
    process.exit(0);
}

if (options.target !== "sim" && options.target !== "hw") {
    process.stderr.write(`--target must be sim or hw\n\n${USAGE}`);
    process.exit(2);
}

// the test files: *.test.mjs in the given files and folders
function findTests(target) {
    const stat = fs.statSync(target, { throwIfNoEntry: false });
    if (!stat) {
        process.stderr.write(`${target} not found\n`);
        process.exit(2);
    }
    if (stat.isFile()) {
        return [target];
    }
    return fs
        .readdirSync(target, { recursive: true })
        .filter(name => name.endsWith(".test.mjs"))
        .sort()
        .map(name => path.join(target, name));
}

// "unit" and "system" select the unit tests and all the system tests; the
// default is both (only the system tests with --target hw)
let runUnit = positionals.length === 0 && options.target === "sim";
let runPackaging = false;
const targets = [];
for (const positional of positionals) {
    if (positional === "unit") {
        runUnit = true;
    } else if (positional === "packaging") {
        runPackaging = true;
    } else if (positional === "system") {
        targets.push(path.join(HERE, "system"));
    } else {
        targets.push(path.resolve(positional));
    }
}
if (positionals.length === 0) {
    targets.push(path.join(HERE, "system"));
}
const files = targets.flatMap(findTests);
if (!runUnit && !runPackaging && files.length === 0) {
    process.stderr.write("no test files\n");
    process.exit(2);
}

let failed = false;

// The unit tests (C, C++): configured and built with CMake in tests/unit/build,
// -k patterns are passed as name filters (a substring of the test name).
function runUnitTests() {
    const source = path.join(HERE, "unit");
    const build = path.join(source, "build");
    const run = (command, args) => spawnSync(command, args, { stdio: "inherit" }).status === 0;
    if (!fs.existsSync(path.join(build, "CMakeCache.txt"))) {
        if (!run("cmake", ["-S", source, "-B", build])) {
            return false;
        }
    }
    if (!run("cmake", ["--build", build, "--config", "Debug"])) {
        return false;
    }
    const exe =
        process.platform === "win32" ? path.join(build, "Debug", "unit-tests.exe") : path.join(build, "unit-tests");
    process.stdout.write("\nunit tests\n");
    return run(exe, options.grep ?? []);
}

if (runUnit && !runUnitTests()) {
    failed = true;
}

// The tests of the packages don't need the simulator.
if (runPackaging) {
    const result = spawnSync(
        process.execPath,
        [
            "--test",
            "--test-reporter=spec",
            ...(options.grep ?? []).map(pattern => `--test-name-pattern=${pattern}`),
            ...findTests(path.join(HERE, "packaging")),
        ],
        { stdio: "inherit" }
    );
    if (result.status !== 0) {
        failed = true;
    }
}

if (files.length > 0) {
    const env = { ...process.env, BB3_TEST_TARGET: options.target };
    if (options["hw-host"]) {
        env.BB3_TEST_HW_HOST = options["hw-host"];
    }
    if (options["hw-port"]) {
        env.BB3_TEST_HW_PORT = options["hw-port"];
    }

    // spec: the readable report also when the output is not a terminal
    const nodeArgs = ["--test", "--test-reporter=spec"];
    for (const pattern of options.grep ?? []) {
        nodeArgs.push(`--test-name-pattern=${pattern}`);
    }

    if (options.target === "hw") {
        // one SCPI connection at a time
        nodeArgs.push("--test-concurrency=1");
    } else {
        // the simulator is copied once for all test files, so the build folder
        // can be rebuilt while the tests run
        const simDir = path.resolve(options["sim-dir"] ?? config.simDir);
        const runDir = newRunDir();
        let exe;
        try {
            exe = copySimulator(simDir, path.join(runDir, "bin"));
        } catch (err) {
            process.stderr.write(`${err.message}\n`);
            process.exit(2);
        }
        env.BB3_TEST_SIM_DIR = simDir;
        env.BB3_TEST_RUN_DIR = runDir;
        env.BB3_TEST_EXE = exe;
        if (options.show) {
            env.BB3_TEST_SHOW = "1";
        }
        if (options.jobs) {
            nodeArgs.push(`--test-concurrency=${options.jobs}`);
        }
        process.stdout.write(`\nsystem tests, run folder: ${runDir}\n`);
    }

    const result = spawnSync(process.execPath, [...nodeArgs, ...files], {
        cwd: REPO_ROOT,
        env,
        stdio: "inherit",
    });
    if (result.status !== 0) {
        failed = true;
    }
}

process.exit(failed ? 1 : 0);
