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

// The version of the packages, for build.mjs and firmware.mjs, and the source files.

import { spawnSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

export const REPO = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

export function run(command, args, spawnOptions = {}) {
    const result = spawnSync(command, args, { maxBuffer: 256 * 1024 * 1024, ...spawnOptions });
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

export function git(folder, ...args) {
    return run("git", ["-C", folder, ...args]);
}

// "0.1", of the program (src/version.cmake)
export function getProgramVersion(repo = REPO) {
    return fs.readFileSync(path.join(repo, "src/version.cmake"), "utf8").match(/BB3_VERSION (\S+)\)/)[1];
}

// The last release of the version of the program before HEAD, "0.1.2" of the tag v0.1.2,
// "" if there is none (or the tags aren't fetched).
function getLastRelease(repo, program) {
    const result = spawnSync("git", ["-C", repo, "describe", "--tags", "--abbrev=0", "--match", `v${program}.*`, "HEAD"], { encoding: "utf8" });
    return result.status === 0 ? result.stdout.trim().slice(1) : "";
}

// version: of a release, e.g. 0.1.2 or 0.1.2+fw1, it must begin with the version of
// the program. Without it the version of a build: the commit, and the time if there are
// changes, so the next one is newer. After the release 0.1.2 it is 0.1.2+git..., newer
// than the release and older than 0.1.3, before the first release of the program
// version 0.1.0~git..., older than 0.1.0 (Debian sorts "~" before, "+" after).
export function getPackageVersion(version, repo = REPO) {
    const program = getProgramVersion(repo);
    if (version) {
        if (!new RegExp(`^${program.replace(".", "\\.")}\\.\\d+([+~].*)?$`).test(version)) {
            process.stderr.write(`the version ${version} doesn't begin with the version of the program, ${program} (src/version.cmake)\n`);
            process.exit(1);
        }
        return version;
    }
    const commit = git(repo, "rev-parse", "--short", "HEAD").trim();
    const changed = git(repo, "status", "--porcelain", "--ignore-submodules=none").trim() !== "";
    const time = changed ? new Date() : new Date(git(repo, "log", "-1", "--format=%cI").trim());
    const stamp = time.toISOString().replace(/[-:T]/g, "").slice(0, 14);
    const release = getLastRelease(repo, program);
    const base = release ? `${release}+git` : `${program}.0~git`;
    return `${base}${stamp}.${commit}${changed ? ".changed" : ""}`;
}

// The source files of a repository: in git or new, without the ignored ones, also those
// of the submodules.
export function listFiles(repo, folder = "") {
    return run("git", ["-C", path.join(repo, folder), "ls-files", "-z", "--cached", "--others", "--exclude-standard"])
        .split("\0")
        .filter(Boolean)
        .flatMap(file => {
            const name = folder ? `${folder}/${file}` : file;
            const stat = fs.lstatSync(path.join(repo, name), { throwIfNoEntry: false });
            if (!stat) {
                return [];
            }
            return stat.isDirectory() ? listFiles(repo, name.replace(/\/$/, "")) : [name];
        });
}
