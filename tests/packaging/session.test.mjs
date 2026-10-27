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

// The desktop session script (packaging/bb3-plus-system/session) with a home
// folder of its own. Needs bash (Git Bash on Windows).

import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

const REPO = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
const SESSION = path.join(REPO, "packaging/bb3-plus-system/session");

const bash =
    process.platform === "win32"
        ? ["C:/Program Files/Git/bin/bash.exe", "C:/Program Files (x86)/Git/bin/bash.exe"].find(fs.existsSync)
        : "/bin/bash";

const slashes = name => name.replaceAll("\\", "/");

// Runs the script with labwc-pi replaced by a script that prints the
// environment and exits with 3. Returns the settings of the panel after it.
function run(t, panel) {
    const home = fs.mkdtempSync(path.join(os.tmpdir(), "bb3-plus-session-"));
    t.after(() => fs.rmSync(home, { recursive: true, force: true }));
    const file = path.join(home, ".config/wf-panel-pi/wf-panel-pi.ini");
    if (panel !== undefined) {
        fs.mkdirSync(path.dirname(file), { recursive: true });
        fs.writeFileSync(file, panel);
    }
    const script = path.join(home, "session");
    const labwc = path.join(home, "labwc");
    fs.writeFileSync(labwc, 'echo "$XDG_CONFIG_DIRS $PATH"; exit 3\n');
    fs.writeFileSync(script, fs.readFileSync(SESSION, "utf8").replace("/usr/bin/labwc-pi", `sh "${slashes(labwc)}"`));
    const env = { ...process.env, HOME: slashes(home), XDG_RUNTIME_DIR: slashes(home) };
    delete env.XDG_CONFIG_HOME;
    delete env.XDG_CONFIG_DIRS;
    const result = spawnSync(bash, ["-c", `sh "${slashes(script)}"`], { encoding: "utf8", env });
    return {
        panel: fs.readFileSync(file, "utf8"),
        out: result.stdout + result.stderr,
        exit: fs.readFileSync(path.join(home, "bb3-plus-session-exit"), "utf8").trim(),
    };
}

test("the environment and the exit code of labwc", t => {
    const { out, exit } = run(t);
    assert.match(out, /^\/etc\/xdg:\/usr\/share\/bb3-plus\/xdg /);
    assert.match(out, / \/usr\/libexec\/bb3-plus\/bin:/);
    assert.equal(exit, "3");
});

test("the panel goes to the monitor", t => {
    const added = "[panel]\nmonitor=HDMI-A-1\n";
    assert.equal(run(t).panel, added);
    assert.equal(run(t, "").panel, added);
    assert.equal(run(t, "[panel]\nlaunchers=a b\n").panel, added + "launchers=a b\n");
    assert.equal(run(t, "[other]\nx=1\n").panel, "[other]\nx=1\n" + added);
});

test("a choice of the user stays", t => {
    for (const panel of ["[panel]\nmonitor=HDMI-A-2\n", "[panel]\nlaunchers=a\nmonitor=HDMI-A-1\n"]) {
        assert.equal(run(t, panel).panel, panel);
    }
});
