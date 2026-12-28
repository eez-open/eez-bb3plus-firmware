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
// The firmwares are folders of this repository (FIRMWARES). They are built from the
// commit HEAD; --worktree: from the files as they are, for tests. The build in an image
// is the last commit that changed its sources; --build-id: this build id in every image
// instead, so images built from different commits can be compared. With names only these
// firmwares are built, no package.

import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";

import { findFirmwareInfo, getInfoText } from "../modules/interface/tools/firmware-info.mjs";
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

// target: the one in the description of the image; folder: the CMake project, the image
// is named after it; variant: another image of the same project, with the CMake preset
// firmware-<variant> and -<variant> at the end of the name of the image; sources: the
// folders the image is built from, for the build
const FIRMWARES = {
    sysmcu: {
        target: "sysmcu",
        folder: "eez-bb3plus-sysmcu-firmware",
        sources: ["eez-bb3plus-sysmcu-firmware", "modules/interface/cmake"],
    },
    // the boards before r4B5, with the STM32H503
    dcp405plus: {
        target: "module",
        folder: "modules/module-dcp405plus",
        sources: ["modules/module-dcp405plus", "modules/interface"],
    },
    // the board r4B5, with the STM32H523
    "dcp405plus-h523": {
        target: "module",
        folder: "modules/module-dcp405plus",
        variant: "h523",
        sources: ["modules/module-dcp405plus", "modules/interface"],
    },
    mio168plus: {
        target: "module",
        folder: "modules/module-mio168plus",
        sources: ["modules/module-mio168plus", "modules/interface"],
    },
    bio2210: {
        target: "module",
        folder: "modules/module-bio2210",
        sources: ["modules/module-bio2210", "modules/interface"],
    },
};

const getPreset = ({ variant }) => (variant ? `firmware-${variant}` : "firmware");
const getImageName = ({ folder, variant }) => path.posix.basename(folder) + (variant ? `-${variant}` : "");

for (const name of names) {
    if (!FIRMWARES[name]) {
        console.error(`unknown firmware ${name}, known: ${Object.keys(FIRMWARES).join(", ")}`);
        process.exit(2);
    }
}

// a release must be the same when it is built again: from a commit, with its build
const version = names.length === 0 ? getPackageVersion(options.version) : null;
if (options.version && (options.worktree || options["build-id"])) {
    console.error(`a release is built from the commit, not with ${options.worktree ? "--worktree" : "--build-id"}`);
    process.exit(1);
}

// the layout of the module assets that this BB3+ knows
const METADATA_VERSION = parseInt(
    fs.readFileSync(path.join(REPO, "src/bb3/module/module-metadata.h"), "utf8").match(/MODULE_METADATA_VERSION = (\d+)/)[1]
);

const work = fs.mkdtempSync(path.join(os.tmpdir(), "bb3-plus-firmware-"));
process.on("exit", () => fs.rmSync(work, { recursive: true, force: true }));

// The build of a firmware: the last commit that changed its sources, and with
// --worktree "-dirty" and the time if files in them are changed.
function getBuild({ sources }) {
    const commit = git(REPO, "log", "-1", "--abbrev=7", "--format=%h", "HEAD", "--", ...sources).trim();
    if (!options.worktree) {
        return commit;
    }
    const changed = git(REPO, "status", "--porcelain", "--untracked-files=no", "--", ...sources).trim() !== "";
    return changed ? `${commit}-dirty ${new Date().toISOString().slice(0, 16).replace("T", " ")}` : commit;
}

const selected = Object.entries(FIRMWARES).filter(([name]) => names.length === 0 || names.includes(name));
const builds = {};
for (const [name, firmware] of selected) {
    builds[name] = options["build-id"] ?? getBuild(firmware);
}

// The sources of the selected firmwares, in work/sources.tar with the folders as in
// this repository.
const sources = [...new Set(selected.flatMap(([, firmware]) => firmware.sources))];
if (options.worktree) {
    const files = [...new Set(sources.flatMap(folder => listFiles(REPO, folder)))];
    fs.writeFileSync(path.join(work, "sources.list"), files.join("\n") + "\n");
    // names without a drive letter: GNU tar takes "C:..." for a remote archive
    run("tar", ["-C", REPO, "-cf", "sources.tar", "-T", "sources.list"], { cwd: work });
} else {
    git(REPO, "archive", "--format=tar", "-o", path.join(work, "sources.tar"), "HEAD", "--", ...sources);
}

run("docker", ["build", "-q", "-t", IMAGE, "-f", path.join(HERE, "firmware.Dockerfile"), HERE], { stdio: ["ignore", "ignore", "inherit"] });

const ROOT = "/build/eez-bb3plus-firmware";
const script = `
set -e
mkdir -p ${ROOT}
tar -C ${ROOT} -xf /work/sources.tar
${selected
    .map(([name, firmware]) => {
        const preset = getPreset(firmware);
        const image = `build/${preset}/${getImageName(firmware)}`;
        return `
mkdir -p /work/out/${name}
cd ${ROOT}/${firmware.folder}
cmake --preset ${preset} -DFIRMWARE_BUILD="${builds[name]}" > /tmp/log || { cat /tmp/log; exit 1; }
cmake --build --preset ${preset} > /tmp/log || { cat /tmp/log; exit 1; }
grep 'warning:' /tmp/log || true
tail -n 1 /tmp/log
cp ${image}.bin ${image}.elf ${image}.hex /work/out/${name}/`;
    })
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
for (const [name, firmware] of selected) {
    const { target } = firmware;
    const built = path.join(work, "out", name);
    const imageName = getImageName(firmware);
    const image = fs.readFileSync(path.join(built, `${imageName}.bin`));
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
        fs.copyFileSync(path.join(built, `${imageName}.${ext}`), path.join(destination, `${name}-${info.version}.${ext}`));
    }
    packageFiles.push([name, `${name}-${info.version}.bin`]);
    lines.push(`${getInfoText(info)}, ${image.length} bytes`);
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
