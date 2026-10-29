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

// labwc reads the configuration of the session (packaging/bb3-plus-system/xdg) without
// an error: a newer labwc shows one as a red bar on the desktop. It is the labwc of
// Debian, the one of Raspberry Pi OS can be newer. Needs Docker, skipped without.

import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import path from "node:path";
import { before, test } from "node:test";
import { fileURLToPath } from "node:url";

const REPO = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
const IMAGE = "bb3-plus-labwc";

const hasDocker = spawnSync("docker", ["info"], { stdio: "ignore" }).status === 0;
const skip = hasDocker ? false : "needs Docker";

before(() => {
    if (hasDocker) {
        const dockerfile = "FROM debian:trixie\nRUN apt-get update && apt-get install -y --no-install-recommends labwc && rm -rf /var/lib/apt/lists/*\n";
        const result = spawnSync("docker", ["build", "-q", "-t", IMAGE, "-"], { encoding: "utf8", input: dockerfile });
        assert.equal(result.status, 0, result.stderr);
    }
});

// Runs labwc without a display, with the configuration as the session has it. Returns
// what it writes about the configuration, and if our autostart file was used.
function run(change = "") {
    const script = `
export XDG_RUNTIME_DIR=/tmp/run XDG_CONFIG_DIRS=/etc/xdg:/tmp/xdg WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1
mkdir -m 700 /tmp/run
cp -r /src /tmp/xdg
${change}
echo 'echo started; kill $LABWC_PID' > /tmp/xdg/labwc/autostart
timeout 20 labwc -m -d 2>&1 | grep -E 'rcxml|src/config|src/action|XML|parser error|read config file|^started'
`;
    const result = spawnSync("docker", ["run", "--rm", "-i", "--network", "none", "-v", `${path.join(REPO, "packaging/bb3-plus-system/xdg")}:/src:ro`, IMAGE, "bash", "-s"], { encoding: "utf8", input: script });
    return { out: result.stdout, errors: result.stdout.split("\n").filter(line => /ERROR|parser error/.test(line)) };
}

test("the configuration has no errors", { skip }, () => {
    const { out, errors } = run();
    assert.match(out, /^started$/m);
    assert.match(out, /\/tmp\/xdg\/labwc\/rc\.xml/);
    assert.deepEqual(errors, []);
});

test("an error is found", { skip }, () => {
    assert.notDeepEqual(run(`sed -i 's/"ToggleAlwaysOnTop"/"Fullscreen"/' /tmp/xdg/labwc/rc.xml`).errors, []);
    assert.notDeepEqual(run(`sed -i 's/<\\/windowRules>//' /tmp/xdg/labwc/rc.xml`).errors, []);
});
