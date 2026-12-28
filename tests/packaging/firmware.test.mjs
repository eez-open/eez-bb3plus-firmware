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

// The firmwares and their package (packaging/firmware.mjs) from the work tree. Needs
// Docker, skipped without it.

import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

import { findFirmwareInfo } from "../../modules/interface/tools/firmware-info.mjs";

const REPO = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
// the firmwares of firmware.mjs: target, name, hardware revision and MCU in the
// description
const FIRMWARES = {
    sysmcu: { target: "sysmcu", name: "SYSMCU", revision: 0xffff, mcu: 0 },
    dcp405plus: { target: "module", name: "DCP405+", revision: 0x0001, mcu: 0x474 },
    "dcp405plus-h523": { target: "module", name: "DCP405+", revision: 0x0405, mcu: 0x478 },
    mio168plus: { target: "module", name: "MIO168+", revision: 0x0001, mcu: 0x421 },
    bio2210: { target: "module", name: "BIO2210", revision: 0x0001, mcu: 0x478 },
};

const skip = spawnSync("docker", ["info"], { stdio: "ignore" }).status === 0 ? false : "needs Docker";

function run(...args) {
    return spawnSync(process.execPath, [path.join(REPO, "packaging/firmware.mjs"), ...args], { encoding: "utf8" });
}

test("the firmwares and the package", { skip }, t => {
    const out = fs.mkdtempSync(path.join(os.tmpdir(), "bb3-plus-firmware-test-"));
    t.after(() => fs.rmSync(out, { recursive: true, force: true }));
    const result = run("--worktree", "--out", out);
    assert.equal(result.status, 0, result.stdout + result.stderr);

    const expected = [];
    for (const [name, { target, name: moduleName, revision, mcu }] of Object.entries(FIRMWARES)) {
        const files = fs.readdirSync(path.join(out, "firmware", name));
        const bin = files.find(file => file.endsWith(".bin"));
        const info = findFirmwareInfo(fs.readFileSync(path.join(out, "firmware", name, bin)));
        assert.equal(info.target, target);
        assert.equal(info.name, moduleName);
        assert.equal(info.moduleRevision, revision);
        assert.equal(info.mcu, mcu);
        assert.equal(bin, `${name}-${info.version}.bin`);
        assert.match(info.build, /^[0-9a-f]{7}(-dirty .*)?$/);
        assert.deepEqual(files.sort(), ["bin", "elf", "hex"].map(ext => `${name}-${info.version}.${ext}`));
        expected.push(`./usr/share/bb3-plus/firmware/${name}/${bin}`);
    }

    const deb = fs.readdirSync(out).find(file => /^bb3-plus-firmware_.*_all\.deb$/.test(file));
    const list = spawnSync("docker", ["run", "--rm", "-v", `${out}:/out:ro`, "bb3-plus-firmware-build", "sh", "-c", `dpkg-deb -c '/out/${deb}' | awk '{print $1, $2, $6}'; dpkg-deb -f '/out/${deb}' Package Architecture`], { encoding: "utf8" });
    assert.equal(list.status, 0, list.stderr);
    for (const file of expected) {
        assert.ok(list.stdout.includes(`-rw-r--r-- root/root ${file}`), list.stdout);
    }
    assert.match(list.stdout, /Package: bb3-plus-firmware\nArchitecture: all/);
});

test("from the commit, the build is the last commit of the sources of the firmware", { skip }, t => {
    const out = fs.mkdtempSync(path.join(os.tmpdir(), "bb3-plus-firmware-test-"));
    t.after(() => fs.rmSync(out, { recursive: true, force: true }));
    const result = run("--out", out, "sysmcu");
    assert.equal(result.status, 0, result.stdout + result.stderr);

    const git = spawnSync("git", ["-C", REPO, "log", "-1", "--abbrev=7", "--format=%h", "HEAD", "--", "eez-bb3plus-sysmcu-firmware", "modules/interface/cmake"], { encoding: "utf8" });
    const files = fs.readdirSync(path.join(out, "firmware", "sysmcu"));
    const info = findFirmwareInfo(fs.readFileSync(path.join(out, "firmware", "sysmcu", files.find(file => file.endsWith(".bin")))));
    assert.equal(info.build, git.stdout.trim());
});

test("a release has the version of the program and is built from the commit", () => {
    let result = run("--version", "9.9.0");
    assert.equal(result.status, 1);
    assert.match(result.stderr, /doesn't begin with the version of the program/);

    const program = fs.readFileSync(path.join(REPO, "src/version.cmake"), "utf8").match(/BB3_VERSION (\S+)\)/)[1];
    result = run("--worktree", "--version", `${program}.0`);
    assert.equal(result.status, 1);
    assert.match(result.stderr, /a release is built from the commit, not with --worktree/);

    result = run("--build-id", "x", "--version", `${program}.0`);
    assert.equal(result.status, 1);
    assert.match(result.stderr, /a release is built from the commit, not with --build-id/);
});

test("unknown firmware", () => {
    const result = run("nothing");
    assert.equal(result.status, 2);
    assert.match(result.stderr, /unknown firmware nothing/);
});
