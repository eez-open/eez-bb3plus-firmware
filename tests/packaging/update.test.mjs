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

// The update of the packages (packaging/bb3-plus/update) with real apt and dpkg
// in a Debian container, and the repository tool (packaging/repo.mjs). The
// packages are small ones with the names of BB3+ (for all architectures). Needs Docker, skipped without.

import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { after, before, test } from "node:test";
import { fileURLToPath } from "node:url";

import { KEY_FILE, add, promote, sourceFile } from "../../packaging/repo.mjs";

const REPO = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
const IMAGE = "bb3-plus-packaging";

const hasDocker = spawnSync("docker", ["info"], { stdio: "ignore" }).status === 0;
const skip = hasDocker ? false : "needs Docker";

let dir;

function docker(args, options = {}) {
    const result = spawnSync("docker", args, { encoding: "utf8", maxBuffer: 64 * 1024 * 1024, ...options });
    assert.equal(result.status, 0, `docker ${args[0]}: ${result.stdout}${result.stderr}`);
    return result.stdout;
}

// Makes the packages name_version_all.deb in the folder debs.
function makePackages(list) {
    const script = list
        .map(
            ({ name, version, depends = "", file = version }) => `
mkdir -p /tmp/p/DEBIAN /tmp/p/usr/share/${name}
echo ${file} > /tmp/p/usr/share/${name}/version
printf 'Package: ${name}\\nVersion: ${version}\\nArchitecture: all\\nMaintainer: test\\n${depends ? `Depends: ${depends}\\n` : ""}Description: test\\n' > /tmp/p/DEBIAN/control
dpkg-deb --build --root-owner-group /tmp/p /out/${name}_${version}_all.deb
rm -rf /tmp/p`
        )
        .join("\n");
    docker(["run", "--rm", "-v", `${path.join(dir, "debs")}:/out`, IMAGE, "sh", "-ec", script]);
}

const deb = (name, version) => path.join(dir, "debs", `${name}_${version}_all.deb`);

before(() => {
    if (!hasDocker) {
        return;
    }
    dir = fs.mkdtempSync(path.join(os.tmpdir(), "bb3-plus-update-"));
    fs.mkdirSync(path.join(dir, "debs"));
    docker(["build", "-q", "-t", IMAGE, "-f", path.join(REPO, "packaging/Dockerfile"), path.join(REPO, "packaging")]);
    makePackages([
        { name: "bb3-plus", version: "1.0.0" },
        { name: "bb3-plus-system", version: "1.0.0", depends: "bb3-plus (>= 1.0.0)" },
        { name: "bb3-plus", version: "1.1.0" },
        { name: "bb3-plus-system", version: "1.1.0", depends: "bb3-plus (>= 1.1.0)" },
        { name: "other", version: "1.0" },
        { name: "other", version: "2.0" },
    ]);
    const repo = path.join(dir, "repo");
    const key = path.join(dir, "key");
    add(repo, key, "testing", ["1.0.0", "1.1.0"].flatMap(v => [deb("bb3-plus", v), deb("bb3-plus-system", v)]).concat([deb("other", "1.0"), deb("other", "2.0")]));
    promote(repo, key, "1.0.0");
});

after(() => {
    if (dir) {
        fs.rmSync(dir, { recursive: true, force: true });
    }
});

// Runs the script in a new container with 1.0.0 (and "other" 1.0) installed and the
// source of the suite. update <action> runs the helper and prints the status.
function run(script, { suite = "testing", network = "none" } = {}) {
    const source = sourceFile("copy:/repo", suite);
    const prepare = `
set -e
tr -d '\\r' < /src/update > /tmp/update.sh
chmod 755 /tmp/update.sh
mkdir -p /usr/share/keyrings /var/lib/bb3-plus/storage/Profiles
cp /repo/${KEY_FILE} /usr/share/keyrings/
printf '%s' '${source}' > /etc/apt/sources.list.d/bb3-plus.sources
rm -f /etc/apt/sources.list.d/debian.sources /etc/apt/apt.conf.d/docker-clean
echo 'setting=1' > /var/lib/bb3-plus/storage/config.txt
echo 'profile' > /var/lib/bb3-plus/storage/Profiles/0.profile
dpkg -i /debs/bb3-plus_1.0.0_all.deb /debs/bb3-plus-system_1.0.0_all.deb /debs/other_1.0_all.deb > /dev/null
set +e
update() {
    /tmp/update.sh "$1" 2> /tmp/err
    echo "== $1: exit $?"
    sort /run/bb3-plus/update
}
version() { dpkg-query -W -f '\${Version}' "$1"; }
`;
    return docker([
        "run", "--rm", "--network", network,
        "-v", `${path.join(REPO, "packaging/bb3-plus")}:/src:ro`,
        "-v", `${path.join(dir, "repo")}:/repo:ro`,
        "-v", `${path.join(dir, "debs")}:/debs:ro`,
        IMAGE, "bash", "-c", prepare + script,
    ]);
}

// The statuses printed by update: { exit, state, ... } in order.
function statuses(output) {
    return output
        .split(/^== /m)
        .slice(1)
        .map(part => {
            const [head, ...lines] = part.split("\n");
            const status = { exit: parseInt(head.match(/exit (\d+)/)[1]) };
            for (const line of lines) {
                const match = /^([a-z]+)=(.*)$/.exec(line);
                if (match) {
                    status[match[1]] = match[2];
                }
            }
            return status;
        });
}

test("check: the newer version, nothing is changed", { skip }, () => {
    const out = run("update check; echo \"V $(version bb3-plus) $(version other)\"");
    const [s] = statuses(out);
    assert.deepEqual([s.exit, s.state, s.installed, s.available, s.downloaded, s.previous], [0, "idle", "1.0.0", "1.1.0", "0", ""], out);
    assert.ok(parseInt(s.size) > 0);
    assert.ok(parseInt(s.time) > 1.7e9);
    assert.match(out, /^V 1\.0\.0 1\.0$/m);
});

test("check: up to date in the suite stable", { skip }, () => {
    const [s] = statuses(run("update check", { suite: "stable" }));
    assert.deepEqual([s.exit, s.state, s.available], [0, "idle", ""]);
});

test("check: no source, no repository, a wrong signature", { skip }, () => {
    // not an error: updated by hand
    let [s] = statuses(run("rm /etc/apt/sources.list.d/bb3-plus.sources; update check"));
    assert.deepEqual([s.exit, s.state, s.message, s.source, s.available], [0, "idle", "", "0", ""]);

    [s] = statuses(run("sed -i 's#copy:/repo#copy:/nothing#' /etc/apt/sources.list.d/bb3-plus.sources; update check"));
    assert.equal(s.state, "failed");
    assert.match(s.message, /^The check for updates failed: /);

    [s] = statuses(run("sed -i 's/^Signed-By.*/Signed-By: \\/usr\\/share\\/keyrings\\/debian-archive-keyring.gpg/' /etc/apt/sources.list.d/bb3-plus.sources; update check"));
    assert.equal(s.state, "failed");
    assert.match(s.message, /^The check for updates failed/);
});

test("download and install: only the BB3+ packages, the settings are kept", { skip }, () => {
    const out = run(`
update check
update download
echo "V $(version bb3-plus) $(version bb3-plus-system)"
ls /var/cache/bb3-plus/current
update install
echo "V $(version bb3-plus) $(version bb3-plus-system) $(version other)"
find /var/lib/bb3-plus/backup -type f | sed 's#.*/backup/[^/]*#B #' | sort
ls /var/lib/bb3-plus/backup`);
    const [, download, install] = statuses(out);
    assert.deepEqual([download.exit, download.state, download.downloaded, download.size], [0, "idle", "1", "0"], out);
    assert.match(out, /^V 1\.0\.0 1\.0\.0$/m);
    assert.deepEqual([install.exit, install.state, install.installed, install.available, install.finished, install.previous], [0, "idle", "1.1.0", "", "installed", "1.0.0"], out);
    assert.equal(install.message, "BB3+ is updated from 1.0.0 to 1.1.0");
    assert.match(out, /^V 1\.1\.0 1\.1\.0 1\.0$/m);
    assert.match(out, /^B \/Profiles\/0\.profile\nB \/config\.txt$/m);
    assert.match(out, /^\d{8}-\d{6}-1\.0\.0$/m);
});

test("rollback: back to the previous version without the repository", { skip }, () => {
    const out = run(`
update check
update rollback
update download
update install
rm /etc/apt/sources.list.d/bb3-plus.sources
rm -rf /var/lib/apt/lists/*
update rollback
echo "V $(version bb3-plus) $(version bb3-plus-system)"
update rollback`);
    const [, none, , , rollback, again] = statuses(out);
    assert.deepEqual([none.exit, none.state, none.message], [1, "failed", "There is no previous version"], out);
    assert.deepEqual([rollback.exit, rollback.state, rollback.finished, rollback.installed, rollback.previous], [0, "idle", "installed", "1.0.0", ""], out);
    assert.match(out, /^V 1\.0\.0 1\.0\.0$/m);
    assert.equal(again.exit, 1);
});

test("install: waits until BB3+ has ended and holds the lock meanwhile", { skip }, () => {
    const out = run(`
update check > /dev/null
update download > /dev/null
cp /bin/sleep /tmp/bb3-plus
/tmp/bb3-plus 4 &
/tmp/update.sh install 2> /dev/null &
sleep 2
grep '^state=' /run/bb3-plus/update
echo "V $(version bb3-plus)"
flock -s -n /run/bb3-plus/update.lock true && echo free || echo locked
flock -s -w 60 /run/bb3-plus/update.lock true
echo "W $(version bb3-plus)"
wait`);
    assert.match(out, /^state=installing\nV 1\.0\.0\nlocked\nW 1\.1\.0$/m, out);
});

test("install fails: the old version stays and BB3+ can start again", { skip }, () => {
    const out = run(`
update check > /dev/null
update download > /dev/null
echo 'DPkg::Pre-Invoke { "exit 1"; };' > /etc/apt/apt.conf.d/99test
update install
echo "V $(version bb3-plus)"
flock -s -n /run/bb3-plus/update.lock true && echo free
rm /etc/apt/apt.conf.d/99test
update install
echo "W $(version bb3-plus)"`);
    const [failed, again] = statuses(out).slice(-2);
    assert.deepEqual([failed.exit, failed.state, failed.finished, failed.installed], [1, "failed", "failed", "1.0.0"], out);
    assert.match(failed.message, /^The installation failed: /);
    assert.match(out, /^V 1\.0\.0\nfree$/m, out);
    assert.deepEqual([again.exit, again.finished], [0, "installed"], out);
    assert.match(out, /^W 1\.1\.0$/m);
});

test("unknown action", { skip }, () => {
    const out = run("/tmp/update.sh 'install;id' 2>&1; echo \"exit $?\"");
    assert.match(out, /usage: update/);
    assert.match(out, /exit 2/);
});
