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

// Builds the BB3+ simulator and the module simulators the system tests use, with the
// commands of .vscode/tasks.json. See README.md.
//
//     node tests/build.mjs

import { spawnSync } from "node:child_process";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";

const REPO = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

const MODULES = [
    path.join(REPO, "modules/module-dcp405plus/simulator"),
    path.join(REPO, "modules/module-mio168plus/simulator"),
    path.join(REPO, "modules/module-bio2210/simulator"),
    path.join(REPO, "modules/module-demo-psu/simulator"),
    path.join(REPO, "modules/module-basic/simulator"),
    path.join(REPO, "modules/module-demo-scope/simulator"),
];

// The Demo Scope in another configuration of its hardware, for its test in
// demo_scope_scpi.test.mjs: in its own build folder (<build>-variant), not
// copied next to the simulator
const SCOPE = path.join(REPO, "modules/module-demo-scope/simulator");
const SCOPE_VARIANT = ["-DSCOPE_SAMPLE_RATE_MHZ=100", "-DSCOPE_ADC_BITS=8", "-DSCOPE_MEMORY_MB=64", "-DSIMULATOR_DIR="];

const jobs = String(os.availableParallelism());

function run(folder, ...args) {
    console.log(`\n${folder}\ncmake ${args.join(" ")}`);
    const result = spawnSync("cmake", args, { cwd: folder, stdio: "inherit" });
    if (result.status !== 0) {
        console.error(result.error?.message ?? `cmake failed (${result.status})`);
        process.exit(1);
    }
}

const simulator = path.join(REPO, "src/simulator");
if (process.platform === "win32") {
    run(simulator, "--preset", "win64");
    run(simulator, "--build", "--preset", "win64-debug");
} else {
    const preset = process.platform === "darwin" ? "macos" : "linux";
    run(simulator, "--preset", preset);
    run(simulator, "--build", "--preset", preset, "-j", jobs);
}

function buildModule(folder, suffix = "", options = []) {
    if (process.platform === "win32") {
        const build = "build/win64" + suffix;
        run(folder, "-S", ".", "-B", build, "-A", "x64", ...options);
        run(folder, "--build", build, "--config", "Debug");
    } else {
        const build = (process.platform === "darwin" ? "build/macos" : "build/linux") + suffix;
        run(folder, "-S", ".", "-B", build, "-DCMAKE_BUILD_TYPE=Debug", ...options);
        run(folder, "--build", build, "-j", jobs);
    }
}

for (const folder of MODULES) {
    buildModule(folder);
}
buildModule(SCOPE, "-variant", SCOPE_VARIANT);
