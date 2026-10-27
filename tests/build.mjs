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
// commands of .vscode/tasks.json. The modules of other repositories are in the folders
// next to this one. See README.md.
//
//     node tests/build.mjs

import { spawnSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";

const REPO = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const NEXT_TO = path.dirname(REPO);

const MODULES = [
    path.join(NEXT_TO, "dib-dcp405plus-fw/simulator"),
    path.join(NEXT_TO, "dib-mio168plus-fw/simulator"),
    path.join(REPO, "eez-bb3plus-module-interface/examples/module-demo-psu"),
    path.join(REPO, "eez-bb3plus-module-interface/examples/module-custom1"),
];

const jobs = String(os.availableParallelism());

function run(folder, ...args) {
    console.log(`\n${folder}\ncmake ${args.join(" ")}`);
    const result = spawnSync("cmake", args, { cwd: folder, stdio: "inherit" });
    if (result.status !== 0) {
        console.error(result.error?.message ?? `cmake failed (${result.status})`);
        process.exit(1);
    }
}

for (const folder of MODULES) {
    if (!fs.existsSync(folder)) {
        console.error(`${folder} not found, the module repositories must be next to this one`);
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

for (const folder of MODULES) {
    if (process.platform === "win32") {
        run(folder, "-S", ".", "-B", "build/win64", "-A", "x64");
        run(folder, "--build", "build/win64", "--config", "Debug");
    } else {
        const build = process.platform === "darwin" ? "build/macos" : "build/linux";
        run(folder, "-S", ".", "-B", build, "-DCMAKE_BUILD_TYPE=Debug");
        run(folder, "--build", build, "-j", jobs);
    }
}
