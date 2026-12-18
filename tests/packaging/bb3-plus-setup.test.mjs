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

// bb3-plus-setup (packaging/bb3-plus-system) in a folder instead of the root of
// a Raspberry Pi OS (BB3_PLUS_SETUP_ROOT). Needs bash (Git Bash on Windows).

import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

const REPO = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
const SYSTEM = path.join(REPO, "packaging/bb3-plus-system");

const bash =
    process.platform === "win32"
        ? ["C:/Program Files/Git/bin/bash.exe", "C:/Program Files (x86)/Git/bin/bash.exe"].find(fs.existsSync)
        : "/bin/bash";

// Raspberry Pi OS 2026-10-06, without the comments
const CONFIG = `# http://rptl.io/configtxt
dtparam=audio=on
camera_auto_detect=1
display_auto_detect=1
auto_initramfs=1
dtoverlay=vc4-kms-v3d
max_framebuffers=2
disable_fw_kms_setup=1
arm_64bit=1
disable_overscan=1
arm_boost=1

[cm4]
otg_mode=1

[cm5]
dtoverlay=dwc2,dr_mode=host

[pi5]
dtoverlay=nospi10

[all]
`;

const CMDLINE =
    "console=serial0,115200 console=tty1 root=PARTUUID=9586d7bf-02 rootfstype=ext4 fsck.repair=yes rootwait quiet splash plymouth.ignore-serial-consoles\n";

const LIGHTDM = `[LightDM]

[Seat:*]
#autologin-user=
greeter-session=pi-greeter-labwc
user-session=rpd-labwc
autologin-user=bb3
autologin-session=rpd-labwc

[XDMCPServer]
`;

const PASSWD = `root:x:0:0:root:/root:/bin/bash
bb3:x:1000:1000::/home/bb3:/bin/bash
other:x:1001:1001::/home/other:/bin/bash
`;

const GROUP = `root:x:0:
dialout:x:20:bb3
plugdev:x:46:bb3
video:x:44:bb3
gpio:x:986:bb3
spi:x:989:bb3
i2c:x:988:
bb3-plus:x:900:
`;

const VIDEO = "video=HDMI-A-2:800x480MR@60D";
const MOUSE = "usbhid.mousepoll=2";
const BOOT_SCREEN = "plymouth.splash=bb3-plus logo.nologo";

class System {
    constructor(t) {
        this.root = fs.mkdtempSync(path.join(os.tmpdir(), "bb3-plus-setup-"));
        t.after(() => fs.rmSync(this.root, { recursive: true, force: true }));
        this.write("boot/firmware/config.txt", CONFIG);
        this.write("boot/firmware/cmdline.txt", CMDLINE);
        fs.mkdirSync(path.join(this.root, "boot/firmware/overlays"));
        this.write("etc/lightdm/lightdm.conf", LIGHTDM);
        this.write("etc/passwd", PASSWD);
        this.write("etc/group", GROUP);
        this.write("usr/share/bb3-plus/boot/config.txt", fs.readFileSync(path.join(SYSTEM, "boot/config.txt")));
        this.write("usr/share/bb3-plus/boot/cmdline.txt", fs.readFileSync(path.join(SYSTEM, "boot/cmdline.txt")));
        this.write("usr/share/bb3-plus/boot/bb3-touch-i2c.dtbo", "overlay");
        this.setTryboot(0);
    }

    write(name, content) {
        const file = path.join(this.root, name);
        fs.mkdirSync(path.dirname(file), { recursive: true });
        fs.writeFileSync(file, content);
    }

    read(name) {
        return fs.readFileSync(path.join(this.root, name), "utf8");
    }

    exists(name) {
        return fs.existsSync(path.join(this.root, name));
    }

    get config() {
        return this.read("boot/firmware/config.txt");
    }

    get cmdline() {
        return this.read("boot/firmware/cmdline.txt");
    }

    get lightdm() {
        return this.read("etc/lightdm/lightdm.conf");
    }

    get mailbox() {
        return this.exists("mailbox.log") ? this.read("mailbox.log").trim().split("\n") : [];
    }

    // the flag of the current start, as the bootloader writes it
    setTryboot(value) {
        this.write("proc/device-tree/chosen/bootloader/tryboot", Buffer.from([0, 0, 0, value]));
    }

    setup(...args) {
        const result = spawnSync(bash, [path.join(SYSTEM, "bb3-plus-setup").replaceAll("\\", "/"), ...args], {
            encoding: "utf8",
            env: { ...process.env, BB3_PLUS_SETUP_ROOT: this.root.replaceAll("\\", "/") },
        });
        return { status: result.status, out: result.stdout + result.stderr };
    }

    setupOk(...args) {
        const { status, out } = this.setup(...args);
        assert.equal(status, 0, out);
        return out;
    }

    // apply and the restart with which it succeeds
    install(...args) {
        this.setupOk("apply", ...args);
        this.setTryboot(1);
        this.setupOk("confirm");
        this.setTryboot(0);
    }
}

// the files of the boot partition that are left over
function bootFiles(system) {
    return fs.readdirSync(path.join(system.root, "boot/firmware")).sort();
}

test("apply --direct changes the files, status is ok", t => {
    const system = new System(t);
    assert.equal(system.setup("status").status, 1);
    system.setupOk("apply", "--direct");

    assert.ok(system.config.startsWith(CONFIG));
    assert.match(system.config, /^# >>> bb3-plus .*\n\[cm5\]\n[^]*dtoverlay=bb3-touch-i2c\n\[all\]\n# <<< bb3-plus\n$/m);
    assert.equal(system.cmdline, `${CMDLINE.trim()} ${VIDEO} ${MOUSE} ${BOOT_SCREEN}\n`);
    assert.equal(system.read("boot/firmware/overlays/bb3-touch-i2c.dtbo"), "overlay");
    assert.match(system.lightdm, /^user-session=bb3-plus$/m);
    assert.match(system.lightdm, /^autologin-session=bb3-plus$/m);
    assert.match(system.lightdm, /^session-cleanup-script=\/usr\/libexec\/bb3-plus\/session-cleanup$/m);
    assert.match(system.lightdm, /^autologin-user=bb3$/m);
    assert.deepEqual(system.read("usermod.log").trim(), "usermod -aG bb3-plus,i2c bb3");
    assert.ok(!system.exists("boot/firmware/tryboot.txt"));

    system.write("etc/group", GROUP.replace("i2c:x:988:", "i2c:x:988:bb3").replace("bb3-plus:x:900:", "bb3-plus:x:900:bb3"));
    const status = system.setup("status");
    assert.equal(status.status, 0, status.out);
});

test("apply tries the boot configuration out first", t => {
    const system = new System(t);
    system.setupOk("apply");

    // nothing is changed yet
    assert.equal(system.config, CONFIG);
    assert.equal(system.cmdline, CMDLINE);
    assert.deepEqual(system.mailbox, ["0x00038064 4 4 1"]);
    const tryboot = system.read("boot/firmware/tryboot.txt");
    assert.ok(tryboot.startsWith(CONFIG));
    assert.match(tryboot, /# <<< bb3-plus\n\[all\]\ncmdline=tryboot-cmdline.txt\n$/);
    assert.equal(system.read("boot/firmware/tryboot-cmdline.txt"), `${CMDLINE.trim()} ${VIDEO} ${MOUSE} ${BOOT_SCREEN}\n`);
    assert.match(system.setup("status").out, /PENDING/);

    // a start without it: nothing happens
    assert.match(system.setupOk("confirm"), /wasn't used/);
    assert.equal(system.config, CONFIG);

    // a start with it
    system.setTryboot(1);
    assert.match(system.setupOk("confirm"), /works/);
    assert.ok(system.config.endsWith("# <<< bb3-plus\n"));
    assert.ok(!system.config.includes("tryboot"));
    assert.equal(system.cmdline, `${CMDLINE.trim()} ${VIDEO} ${MOUSE} ${BOOT_SCREEN}\n`);
    assert.equal(system.read("boot/firmware/config.txt.bb3-plus-backup"), CONFIG);
    assert.ok(!bootFiles(system).some(name => name.startsWith("tryboot") || name.endsWith(".bb3-plus-new")));
    assert.doesNotMatch(system.setup("status").out, /PENDING/);
    assert.equal(system.setupOk("confirm"), "");
});

test("a change of config.txt while a trial waits is not overwritten", t => {
    const system = new System(t);
    system.setupOk("apply");
    system.write("boot/firmware/config.txt", CONFIG + "dtparam=other\n");
    system.setTryboot(1);
    assert.match(system.setupOk("confirm"), /was changed/);
    assert.equal(system.config, CONFIG + "dtparam=other\n");

    // the next apply includes it
    system.setTryboot(0);
    system.install();
    assert.ok(system.config.startsWith(CONFIG + "dtparam=other\n# >>>"));
});

test("apply can be repeated", t => {
    const system = new System(t);
    system.install();
    const { config, cmdline, lightdm } = system;
    const mailbox = system.mailbox.length;
    assert.match(system.setupOk("apply"), /up to date/);
    assert.deepEqual([system.config, system.cmdline, system.lightdm], [config, cmdline, lightdm]);
    assert.equal(system.mailbox.length, mailbox);

    // twice before the restart
    const other = new System(t);
    other.setupOk("apply");
    other.install();
    assert.deepEqual([other.config, other.cmdline, other.lightdm], [config, cmdline, lightdm]);
});

test("remove restores the files", t => {
    const system = new System(t);
    system.install();
    system.setupOk("remove");
    assert.equal(system.config, CONFIG);
    assert.equal(system.cmdline, CMDLINE);
    assert.equal(system.lightdm, LIGHTDM);
    assert.ok(!system.exists("boot/firmware/overlays/bb3-touch-i2c.dtbo"));

    // before the restart
    system.setupOk("apply");
    system.setupOk("remove");
    assert.equal(system.config, CONFIG);
    assert.equal(system.cmdline, CMDLINE);
    assert.equal(system.lightdm, LIGHTDM);
    assert.ok(!bootFiles(system).some(name => name.startsWith("tryboot")));
    assert.equal(system.mailbox.at(-1), "0x00038064 4 4 0");
});

test("remove keeps what the user has changed", t => {
    const system = new System(t);
    system.install();
    system.write("boot/firmware/config.txt", "dtparam=first\n" + system.config + "dtparam=last\n");
    system.write("boot/firmware/cmdline.txt", system.cmdline.trim() + " mine=1\n");
    system.write("etc/lightdm/lightdm.conf", system.lightdm.replace("autologin-session=bb3-plus", "autologin-session=labwc"));
    system.setupOk("remove");
    assert.equal(system.config, "dtparam=first\n" + CONFIG + "dtparam=last\n");
    assert.equal(system.cmdline, `${CMDLINE.trim()} mine=1\n`);
    assert.match(system.lightdm, /^autologin-session=labwc$/m);
    assert.match(system.lightdm, /^user-session=rpd-labwc$/m);
});

test("a new version of the block replaces the old one", t => {
    const system = new System(t);
    system.install();
    const block = system.read("usr/share/bb3-plus/boot/config.txt");
    system.write("usr/share/bb3-plus/boot/config.txt", block.replace("[all]\n", "new_option=1\n[all]\n"));
    assert.match(system.setup("status").out, /MISSING +config.txt/);
    system.install();
    assert.equal(system.config.match(/# >>> bb3-plus/g).length, 1);
    assert.match(system.config, /new_option=1/);
    system.setupOk("remove");
    assert.equal(system.config, CONFIG);
});

test("parameters of the user in cmdline.txt stay", t => {
    const system = new System(t);
    const line = `video=HDMI-A-1:1280x720 video=HDMI-A-2:640x480 ${MOUSE} logo.nologo plymouth.splash=pix ${CMDLINE.trim()}`;
    system.write("boot/firmware/cmdline.txt", line + "\n");
    system.install();
    assert.equal(system.cmdline, line + "\n");
    const { status, out } = system.setup("status");
    assert.equal(status, 1);
    assert.match(out, /DIFFERENT cmdline.txt: video=HDMI-A-2:640x480 instead of/);
    assert.match(out, /DIFFERENT cmdline.txt: plymouth.splash=pix instead of plymouth.splash=bb3-plus/);
    assert.match(out, /ok +cmdline.txt: logo.nologo/);
    system.setupOk("remove");
    assert.equal(system.cmdline, line + "\n");
});

test("conflicting lines of config.txt are reported, not removed", t => {
    const system = new System(t);
    const conflict = "dtoverlay=rp1-pio-uart,tx_pin=3,rx_pin=2\n#dtoverlay=spi5-1cs\ndtoverlay=spi3-1cs\n";
    system.write("boot/firmware/config.txt", CONFIG + conflict);
    assert.match(system.setupOk("apply", "--direct"), /conflict[^]*rp1-pio-uart[^]*spi3-1cs/);
    assert.ok(system.config.startsWith(CONFIG + conflict));
    const { status, out } = system.setup("status");
    assert.equal(status, 1);
    assert.match(out, /CONFLICT +config.txt: line \d+:dtoverlay=rp1-pio-uart/);
    assert.doesNotMatch(out, /spi5-1cs/);
});

test("config.txt without a new line at the end", t => {
    const system = new System(t);
    system.write("boot/firmware/config.txt", CONFIG.trimEnd());
    system.install();
    assert.match(system.config, /^\[all\]\n# >>> bb3-plus/m);
});

test("a tryboot.txt of something else is not overwritten", t => {
    const system = new System(t);
    system.write("boot/firmware/tryboot.txt", "other");
    const { status, out } = system.setup("apply");
    assert.equal(status, 1);
    assert.match(out, /--direct/);
    assert.equal(system.read("boot/firmware/tryboot.txt"), "other");
    assert.equal(system.config, CONFIG);
});

test("the user: the automatic login, the first user, --user", t => {
    const system = new System(t);
    system.write("etc/lightdm/lightdm.conf", LIGHTDM.replace("autologin-user=bb3\n", ""));
    system.setupOk("apply", "--direct");
    assert.match(system.lightdm, /^autologin-user=bb3$/m);
    system.setupOk("remove");
    assert.doesNotMatch(system.lightdm, /^autologin-user=/m);

    system.setupOk("apply", "--direct", "--user", "other");
    assert.match(system.lightdm, /^autologin-user=other$/m);
    assert.match(system.read("usermod.log"), /dialout.* other$/m);
    // it is remembered
    system.setupOk("apply", "--direct");
    assert.match(system.lightdm, /^autologin-user=other$/m);

    assert.equal(system.setup("apply", "--user", "nobody-else").status, 1);
});

test("an image without a user and without lightdm.conf", t => {
    const system = new System(t);
    system.write("etc/passwd", "root:x:0:0:root:/root:/bin/bash\n");
    fs.rmSync(path.join(system.root, "etc/lightdm/lightdm.conf"));
    assert.match(system.setupOk("apply", "--direct"), /no user yet/);
    assert.ok(system.config.endsWith("# <<< bb3-plus\n"));
});

test("boot-once", t => {
    const system = new System(t);
    system.setupOk("boot-once", "nvme");
    system.setupOk("boot-once", "emmc");
    assert.deepEqual(system.mailbox, ["0x0003808b 4 4 0xf2416", "0x0003808b 4 4 0xf2461"]);
    assert.equal(system.setup("boot-once", "floppy").status, 2);
});

test("usage", t => {
    const system = new System(t);
    assert.match(system.setupOk("--help"), /^usage:/);
    assert.equal(system.setup().status, 2);
    assert.equal(system.setup("nonsense").status, 2);
});
