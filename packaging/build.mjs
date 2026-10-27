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

// Builds the Debian packages of BB3+ (debian/) in a Docker container, for
// arm64 and Debian trixie. See packaging/README.md.
//
//     node packaging/build.mjs [--version VERSION] [--out FOLDER]

import { spawnSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.dirname(HERE);
const IMAGE = "bb3-plus-packaging";

const { values: options } = parseArgs({
    options: {
        version: { type: "string" },
        out: { type: "string", default: path.join(HERE, "out") },
    },
});

function run(command, args, spawnOptions = {}) {
    const result = spawnSync(command, args, { maxBuffer: 64 * 1024 * 1024, ...spawnOptions });
    if (result.error) {
        throw result.error;
    }
    if (result.status !== 0) {
        process.stderr.write(result.stderr ?? "");
        process.stderr.write(`${command} ${args[0]} failed\n`);
        process.exit(1);
    }
    return result.stdout?.toString() ?? "";
}

const git = (...args) => run("git", ["-C", REPO, ...args]);

// The version: --version, or the base version of debian/changelog with the
// commit. A build of changed files gets the time, so the next one is newer.
function getVersion() {
    if (options.version) {
        return options.version;
    }
    const base = fs.readFileSync(path.join(REPO, "debian/changelog"), "utf8").match(/\((.*?)\)/)[1];
    const commit = git("rev-parse", "--short", "HEAD").trim();
    const changed = git("status", "--porcelain", "--ignore-submodules=none").trim() !== "";
    const time = changed ? new Date() : new Date(git("log", "-1", "--format=%cI").trim());
    const stamp = time.toISOString().replace(/[-:T]/g, "").slice(0, 14);
    return `${base}~git${stamp}.${commit}${changed ? ".changed" : ""}`;
}

// The source files: in git or new, without the ignored ones, also those of the
// submodules.
function listFiles(folder) {
    const files = run("git", ["-C", path.join(REPO, folder), "ls-files", "-z", "--cached", "--others", "--exclude-standard"])
        .split("\0")
        .filter(Boolean);
    return files.flatMap(file => {
        const name = folder ? `${folder}/${file}` : file;
        const stat = fs.lstatSync(path.join(REPO, name), { throwIfNoEntry: false });
        if (!stat) {
            return [];
        }
        return stat.isDirectory() ? listFiles(name.replace(/\/$/, "")) : [name];
    });
}

const version = getVersion();
const out = path.resolve(options.out);
fs.mkdirSync(out, { recursive: true });

process.stdout.write(`bb3-plus ${version}\n`);
run("docker", ["build", "-q", "-t", IMAGE, "-f", path.join(HERE, "Dockerfile"), HERE], { stdio: "inherit" });

// the repository is copied in the container: a bind mount of Windows is slow
// and all its files are executable
const script = `
set -e
mkdir -p /build/bb3-plus
cd /build/bb3-plus
tar -C /repo --null -T - -cf - | tar -xf -
find . -type f -exec chmod 644 {} +
chmod 755 debian/rules
{
    echo "bb3-plus ($VERSION) trixie; urgency=medium"
    echo
    echo "  * Build of $VERSION."
    echo
    echo " -- Envox d.o.o. <eez@envox.hr>  $(date -R)"
    echo
    cat debian/changelog
} > /build/changelog
mv /build/changelog debian/changelog
export DEB_BUILD_OPTIONS="parallel=$(nproc) nocheck"
dpkg-buildpackage -us -uc -b -aarm64
cd ..
lintian --no-tag-display-limit --suppress-tags initial-upload-closes-no-bugs *.changes || true
cp *.deb /out/
`;

run("docker", ["run", "--rm", "-i", "-e", `VERSION=${version}`, "-v", `${REPO}:/repo:ro`, "-v", `${out}:/out`, IMAGE, "bash", "-c", script], {
    input: listFiles("").join("\0"),
    stdio: ["pipe", "inherit", "inherit"],
});

process.stdout.write(`packages in ${out}\n`);
