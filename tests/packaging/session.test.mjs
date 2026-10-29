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
    // as the one of the Raspberry Pi desktop
    fs.writeFileSync(labwc, 'if true; then\n    export WLR_DRM_FORCE_LIBLIFTOFF=1\nfi\necho "$XDG_CONFIG_DIRS $PATH liftoff=$WLR_DRM_FORCE_LIBLIFTOFF"; exit 3\n');
    fs.writeFileSync(script, fs.readFileSync(SESSION, "utf8").replace("LABWC_PI=/usr/bin/labwc-pi", `LABWC_PI="${slashes(labwc)}"`));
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
    assert.match(out, / liftoff=0$/m);
    assert.equal(exit, "3");
});

test("the panel goes to the monitor", t => {
    const added = "[panel]\nmonitor=HDMI-A-1\n";
    assert.equal(run(t).panel, added);
    assert.equal(run(t, "").panel, added);
    assert.equal(run(t, "[panel]\nlaunchers=a b\n").panel, added + "launchers=a b\n");
    assert.equal(run(t, "[other]\nx=1\n").panel, "[other]\nx=1\n" + added);
});

// Runs a script of the package with commands that are scripts too: { name: body }, those
// in /usr/bin are replaced in the script. Returns the output.
function runScript(t, file, args, commands, { replace = [], timeout = 20000 } = {}) {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), "bb3-plus-script-"));
    t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
    let script = fs.readFileSync(path.join(REPO, "packaging/bb3-plus-system", file), "utf8");
    for (const [name, body] of Object.entries(commands)) {
        fs.writeFileSync(path.join(dir, name), `#!/bin/sh\n${body}\n`, { mode: 0o755 });
        script = script.replaceAll(`/usr/bin/${name}`, `${slashes(dir)}/${name}`);
    }
    for (const [a, b] of replace) {
        assert.ok(script.includes(a), a);
        script = script.replaceAll(a, b);
    }
    fs.writeFileSync(path.join(dir, "script"), script);
    const quoted = args.map(arg => `'${arg}'`).join(" ");
    const result = spawnSync(bash, ["-c", `cd "${slashes(dir)}"; PATH="$PWD:$PATH"; sh ./script ${quoted}`], { encoding: "utf8", timeout });
    return { out: result.stdout, err: result.stderr, dir };
}

test("wlopm doesn't switch the TFT off", t => {
    const wlopm = 'if [ $# = 0 ]; then printf "HDMI-A-1 on\\nHDMI-A-2 on\\nDP-1 off\\n"; else echo "[$*]"; fi';
    const run = (...args) => runScript(t, "bin/wlopm", args, { wlopm }).out.trim();
    assert.equal(run("--off", "*"), "[--off HDMI-A-1 --off DP-1]");
    assert.equal(run("--toggle", "*"), "[--toggle HDMI-A-1 --toggle DP-1]");
    assert.equal(run("--on", "*"), "[--on *]");
    assert.equal(run("--off", "HDMI-A-1", "--on", "DP-1"), "[--off HDMI-A-1 --on DP-1]");
    assert.equal(run("--json"), "[--json]");
    assert.match(run(), /^HDMI-A-1 on/);
    // the TFT only
    assert.equal(runScript(t, "bin/wlopm", ["--off", "*"], { wlopm: 'if [ $# = 0 ]; then echo "HDMI-A-2 on"; else echo "[$*]"; fi' }).out, "");
});

test("the TFT is switched on again", t => {
    const output = (mode, scale = "1.000000", transform = "normal") => `cat <<EOF
HDMI-A-1 "AOC"
  Modes:
    1920x1080 px, 60.000000 Hz (preferred, current)
  Transform: 90
  Scale: 2.000000
HDMI-A-2 "(null)"
  Modes:
    1024x768 px, 60.004002 Hz${mode === "1024x768" ? " (current)" : ""}
    800x480 px, 59.354000 Hz${mode === "800x480" ? " (current)" : ""}
  Transform: ${transform}
  Scale: ${scale}
EOF`;
    // four turns of the loop
    const run = (list, { enabled = "enabled", dpms = "On", fail = false } = {}) =>
        runScript(t, "display", [], {
            "wlr-randr": `if [ $# = 0 ]; then\n${list}\nelse echo "randr $*"${fail ? "; exit 1" : ""}; fi`,
            wlopm: 'echo "wlopm $*"',
            sleep: 'echo x >> sleeps; [ $(wc -l < sleeps) -lt 4 ] || kill $PPID',
        }, {
            replace: [["DRM=/sys/class/drm", `DRM=.; mkdir card1-HDMI-A-2; echo ${enabled} > card1-HDMI-A-2/enabled; echo ${dpms} > card1-HDMI-A-2/dpms`]],
        });
    const restore = "randr --output HDMI-A-2 --on --mode 800x480 --scale 1 --transform normal\nwlopm --on HDMI-A-2\nthe TFT was off or changed, it is restored\n";
    assert.equal(run(output("800x480")).out, "");
    // the mode only in the first turn here, each turn the rest
    assert.equal(run(output("1024x768")).out, restore);
    assert.equal(run(output("800x480", "2.000000")).out, restore);
    assert.equal(run(output("800x480", "1.000000", "90")).out, restore);
    assert.equal(run(output("800x480"), { dpms: "Off" }).out, restore.repeat(4));
    assert.equal(run(output("800x480"), { enabled: "disabled" }).out, restore.repeat(4));
    // labwc has ended
    assert.equal(run("exit 1").out, "");
    const failed = run(output("800x480"), { enabled: "disabled", fail: true });
    assert.equal(failed.err.match(/can't be restored/g).length, 1);
});

test("a choice of the user stays", t => {
    for (const panel of ["[panel]\nmonitor=HDMI-A-2\n", "[panel]\nlaunchers=a\nmonitor=HDMI-A-1\n"]) {
        assert.equal(run(t, panel).panel, panel);
    }
});
