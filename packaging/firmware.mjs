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

// Builds the firmwares of SYSMCU and of our modules in a Docker container, and the
// package bb3-plus-firmware. See packaging/README.md.
//
//     node packaging/firmware.mjs [--worktree] [--build-id ID] [--version VERSION] [--out FOLDER] [NAME ...]
//
// The repositories and their commits are in firmware.json. They are taken from the
// folders next to this repository, or cloned. --worktree: the files in those folders as
// they are, for tests. --build-id: this build id in every image instead of the commit, so
// images built from different commits can be compared. With names only these firmwares
// are built, no package.

import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";

import { findFirmwareInfo } from "../eez-bb3plus-module-interface/tools/firmware-info.mjs";
import { REPO, getPackageVersion, git, listFiles, run } from "./version.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const IMAGE = "bb3-plus-firmware-build";
// platform/firmware_upload.h
const SYSMCU_APP_MAX_SIZE = 30720;

const { values: options, positionals: names } = parseArgs({
    allowPositionals: true,
    options: {
        worktree: { type: "boolean", default: false },
        "build-id": { type: "string" },
        version: { type: "string" },
        out: { type: "string", default: path.join(HERE, "out") },
    },
});

const config = JSON.parse(fs.readFileSync(path.join(HERE, "firmware.json"), "utf8"));
for (const name of names) {
    if (!config[name]) {
        console.error(`unknown firmware ${name}, known: ${Object.keys(config).join(", ")}`);
        process.exit(2);
    }
}

// a release must be the same when it is built again
const version = names.length === 0 ? getPackageVersion(options.version) : null;
if (options.version) {
    if (options["build-id"]) {
        console.error("a release has the commits as build ids, not --build-id");
        process.exit(1);
    }
    for (const [name, { ref }] of Object.entries(config)) {
        if (options.worktree || !/^([0-9a-f]{40}|v\d+\.\d+)$/.test(ref)) {
            console.error(`${name}: a release needs a commit or a tag in firmware.json, not ${options.worktree ? "the work tree" : ref}`);
            process.exit(1);
        }
    }
}

// the layout of the module assets that this BB3+ knows
const METADATA_VERSION = parseInt(
    fs.readFileSync(path.join(REPO, "src/bb3/module/module-metadata.h"), "utf8").match(/MODULE_METADATA_VERSION = (\d+)/)[1]
);

const work = fs.mkdtempSync(path.join(os.tmpdir(), "bb3-plus-firmware-"));
process.on("exit", () => fs.rmSync(work, { recursive: true, force: true }));

// Packs the sources into work/<name>.tar. Returns what tells the build apart.
function packSources(name, { repo, folder, ref }) {
    const local = path.join(path.dirname(REPO), folder);
    const tar = path.join(work, `${name}.tar`);

    if (options.worktree) {
        const list = path.join(work, `${name}.list`);
        fs.writeFileSync(list, listFiles(local).join("\n") + "\n");
        run("tar", ["-C", local, "-cf", path.basename(tar), "-T", path.basename(list), ...[]], { cwd: work, shell: false });
        const commit = git(local, "rev-parse", "--short=7", "HEAD").trim();
        const changed = git(local, "status", "--porcelain", "--untracked-files=no").trim() !== "";
        return changed ? `${commit}-dirty ${new Date().toISOString().slice(0, 16).replace("T", " ")}` : commit;
    }

    let source = local;
    if (!fs.existsSync(path.join(local, ".git"))) {
        source = path.join(work, folder);
        run("git", ["clone", "-q", "--filter=blob:none", "--no-checkout", repo, source], { stdio: "inherit" });
    }
    git(source, "archive", "--format=tar", "-o", tar, ref);
    return git(source, "rev-parse", "--short=7", `${ref}^{commit}`).trim();
}

// The module interface of this repository (the submodule), for all modules.
const interfaceFolder = "eez-bb3plus-module-interface";
{
    const folder = path.join(REPO, interfaceFolder);
    const tar = path.join(work, "interface.tar");
    if (options.worktree) {
        fs.writeFileSync(path.join(work, "interface.list"), listFiles(folder).join("\n") + "\n");
        run("tar", ["-C", folder, "-cf", "interface.tar", "-T", "interface.list"], { cwd: work });
    } else {
        const commit = git(REPO, "ls-tree", "HEAD", interfaceFolder).split(/\s+/)[2];
        git(folder, "archive", "--format=tar", "-o", tar, commit);
    }
}

const selected = Object.entries(config).filter(([name]) => names.length === 0 || names.includes(name));
const builds = {};
for (const [name, firmware] of selected) {
    const commit = packSources(name, firmware);
    builds[name] = options["build-id"] ?? commit;
}

run("docker", ["build", "-q", "-t", IMAGE, "-f", path.join(HERE, "firmware.Dockerfile"), HERE], { stdio: ["ignore", "ignore", "inherit"] });

// the layout of the folders as on a PC of a developer: the interface is in the BB3+ folder
const script = `
set -e
mkdir -p /build/eez-bb3plus-cm5-firmware/${interfaceFolder}
tar -C /build/eez-bb3plus-cm5-firmware/${interfaceFolder} -xf /work/interface.tar
${selected
    .map(
        ([name, { folder }]) => `
mkdir -p /build/${folder} /work/out/${name}
cd /build/${folder}
tar -xf /work/${name}.tar
cmake --preset firmware -DFIRMWARE_BUILD="${builds[name]}" > /tmp/log || { cat /tmp/log; exit 1; }
cmake --build --preset firmware > /tmp/log || { cat /tmp/log; exit 1; }
grep 'warning:' /tmp/log || true
tail -n 1 /tmp/log
cp build/firmware/${folder}.bin build/firmware/${folder}.elf build/firmware/${folder}.hex /work/out/${name}/`
    )
    .join("\n")}
chmod -R a+rwX /work/out
`;
run("docker", ["run", "--rm", "-v", `${work}:/work`, IMAGE, "bash", "-c", script], { stdio: ["ignore", "inherit", "inherit"] });

// ------------------------------------------------------------------------------
// Checks, then packaging/out/firmware/<name>/<name>-<version>.{bin,hex,elf}

const out = path.resolve(options.out);
const firmwareOut = path.join(out, "firmware");
const packageFiles = [];
const lines = [];
for (const [name, { folder, target }] of selected) {
    const built = path.join(work, "out", name);
    const image = fs.readFileSync(path.join(built, `${folder}.bin`));
    const info = findFirmwareInfo(image);
    const problems = [];
    if (!info) {
        problems.push("no description");
    } else {
        if (info.target !== target) {
            problems.push(`the firmware is for ${info.target}`);
        }
        if (info.build !== builds[name].slice(0, 31)) {
            problems.push(`the build is ${info.build}`);
        }
        if (target === "module" && info.metadataVersion !== METADATA_VERSION) {
            problems.push(`the layout of the assets is ${info.metadataVersion}, BB3+ knows ${METADATA_VERSION}`);
        }
        if (target === "sysmcu" && image.length > SYSMCU_APP_MAX_SIZE) {
            problems.push(`${image.length} bytes, at most ${SYSMCU_APP_MAX_SIZE}`);
        }
    }
    if (problems.length > 0) {
        console.error(`${name}: ${problems.join(", ")}`);
        process.exit(1);
    }

    const destination = path.join(firmwareOut, name);
    fs.rmSync(destination, { recursive: true, force: true });
    fs.mkdirSync(destination, { recursive: true });
    for (const ext of ["bin", "hex", "elf"]) {
        fs.copyFileSync(path.join(built, `${folder}.${ext}`), path.join(destination, `${name}-${info.version}.${ext}`));
    }
    packageFiles.push([name, `${name}-${info.version}.bin`]);
    lines.push(`${info.brand} ${info.name} ${info.version} (${info.build}), ${image.length} bytes`);
    console.log(lines.at(-1));
}

if (names.length > 0) {
    process.exit(0);
}

// ------------------------------------------------------------------------------
// The package

const root = path.join(work, "package");
for (const [name, file] of packageFiles) {
    const folder = path.join(root, "usr/share/bb3-plus/firmware", name);
    fs.mkdirSync(folder, { recursive: true });
    fs.copyFileSync(path.join(firmwareOut, name, file), path.join(folder, file));
}
fs.mkdirSync(path.join(root, "usr/share/doc/bb3-plus-firmware"), { recursive: true });
fs.writeFileSync(path.join(root, "usr/share/doc/bb3-plus-firmware/versions"), lines.join("\n") + "\n");
fs.copyFileSync(path.join(REPO, "debian/copyright"), path.join(root, "usr/share/doc/bb3-plus-firmware/copyright"));
fs.mkdirSync(path.join(root, "DEBIAN"));
fs.writeFileSync(
    path.join(root, "DEBIAN/control"),
    `Package: bb3-plus-firmware
Version: ${version}
Architecture: all
Maintainer: Envox d.o.o. <eez@envox.hr>
Section: electronics
Priority: optional
Homepage: https://www.envox.eu
Description: EEZ BB3+ firmware of the modules and SYSMCU
 The firmware of the modules and of SYSMCU of the EEZ BB3+. BB3+ offers it on its
 System update page, nothing is updated without a question.
 .
${lines.map(line => ` ${line.replace(/, \d+ bytes$/, "")}\n`).join(" .\n")}`
);
const deb = `bb3-plus-firmware_${version}_all.deb`;
run("docker", ["run", "--rm", "-v", `${work}:/work`, IMAGE, "bash", "-ec", `cp -r /work/package /tmp/p; find /tmp/p -type d -exec chmod 755 {} +; find /tmp/p -type f -exec chmod 644 {} +; dpkg-deb --build --root-owner-group /tmp/p "/work/${deb}" > /dev/null; chmod a+rw "/work/${deb}"`]);
fs.copyFileSync(path.join(work, deb), path.join(out, deb));
console.log(`package ${path.join(out, deb)}`);
