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

// The version of the packages without --version (packaging/version.mjs), in a git
// repository of its own. The order of the versions is checked with dpkg in Docker,
// skipped without it.

import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { test } from "node:test";

import { getPackageVersion } from "../../packaging/version.mjs";

const hasDocker = spawnSync("docker", ["info"], { stdio: "ignore" }).status === 0;

function git(repo, ...args) {
    const result = spawnSync("git", ["-C", repo, ...args], { encoding: "utf8" });
    assert.equal(result.status, 0, result.stderr);
    return result.stdout.trim();
}

function newRepo(t) {
    const repo = fs.mkdtempSync(path.join(os.tmpdir(), "bb3-plus-version-"));
    t.after(() => fs.rmSync(repo, { recursive: true, force: true }));
    fs.mkdirSync(path.join(repo, "src"));
    fs.writeFileSync(path.join(repo, "src/version.cmake"), "set(BB3_VERSION 0.1)\n");
    git(repo, "init", "-q");
    git(repo, "config", "user.email", "test@example.com");
    git(repo, "config", "user.name", "test");
    git(repo, "config", "commit.gpgsign", "false");
    git(repo, "config", "tag.gpgsign", "false");
    git(repo, "add", "src/version.cmake");
    commit(repo, "a");
    return repo;
}

function commit(repo, name) {
    fs.writeFileSync(path.join(repo, name), name);
    git(repo, "add", name);
    git(repo, "commit", "-q", "-m", name);
    return git(repo, "rev-parse", "--short", "HEAD");
}

// a < b for dpkg
function isOlder(a, b) {
    const result = spawnSync("docker", ["run", "--rm", "debian:trixie", "dpkg", "--compare-versions", a, "lt", b]);
    return result.status === 0;
}

test("a build before the first release, after it, and of a new program version", t => {
    const repo = newRepo(t);
    const before = getPackageVersion(undefined, repo);
    assert.match(before, new RegExp(`^0\\.1\\.0~git\\d{14}\\.${git(repo, "rev-parse", "--short", "HEAD")}$`));

    git(repo, "tag", "v0.1.0");
    // a build of the commit of the release
    assert.match(getPackageVersion(undefined, repo), /^0\.1\.0\+git\d{14}\.[0-9a-f]+$/);

    const head = commit(repo, "b");
    const after = getPackageVersion(undefined, repo);
    assert.match(after, new RegExp(`^0\\.1\\.0\\+git\\d{14}\\.${head}$`));

    // a later release, and a tag of another version of the program doesn't count
    git(repo, "tag", "v0.1.1");
    git(repo, "tag", "v0.2.0");
    commit(repo, "c");
    const later = getPackageVersion(undefined, repo);
    assert.match(later, /^0\.1\.1\+git/);

    fs.writeFileSync(path.join(repo, "src/version.cmake"), "set(BB3_VERSION 0.2)\n");
    git(repo, "commit", "-q", "-am", "0.2");
    commit(repo, "d");
    assert.match(getPackageVersion(undefined, repo), /^0\.2\.0\+git/);

    fs.writeFileSync(path.join(repo, "src/version.cmake"), "set(BB3_VERSION 0.3)\n");
    assert.match(getPackageVersion(undefined, repo), /^0\.3\.0~git\d{14}\.[0-9a-f]+\.changed$/);

    if (hasDocker) {
        assert.ok(isOlder(before, "0.1.0"));
        assert.ok(isOlder("0.1.0", after));
        assert.ok(isOlder(after, "0.1.1"));
        assert.ok(isOlder("0.1.1", later));
    }
});

test("a release", t => {
    const repo = newRepo(t);
    assert.equal(getPackageVersion("0.1.3", repo), "0.1.3");
    assert.equal(getPackageVersion("0.1.3+fw1", repo), "0.1.3+fw1");
});
