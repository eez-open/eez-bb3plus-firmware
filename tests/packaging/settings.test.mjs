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

// The settings of Linux (packaging/bb3-plus/settings) in a Debian container, as root. The
// commands of NetworkManager and systemd are fakes that write their arguments into a log,
// the password is set with the real ones. Needs Docker, skipped without.

import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import path from "node:path";
import { before, test } from "node:test";
import { fileURLToPath } from "node:url";

const REPO = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
const IMAGE = "bb3-plus-packaging";

const hasDocker = spawnSync("docker", ["info"], { stdio: "ignore" }).status === 0;
const skip = hasDocker ? false : "needs Docker";

before(() => {
    if (hasDocker) {
        const result = spawnSync("docker", ["build", "-q", "-t", IMAGE, "-f", path.join(REPO, "packaging/Dockerfile"), path.join(REPO, "packaging")], { encoding: "utf8" });
        assert.equal(result.status, 0, result.stderr);
    }
});

// what the fakes answer, by their arguments; the rest is an empty answer
const NMCLI = {
    "-t -f DEVICE,TYPE,STATE device": "lo:loopback:unmanaged\neth7:ethernet:connected\n",
    "-g GENERAL.CON-UUID device show eth7": "uuid-1\n",
    "-g GENERAL.STATE device show eth7": "100 (connected)\n",
    "-t -f UUID,TYPE connection show": "uuid-0:loopback\nuuid-1:802-3-ethernet\n",
    "-g connection.interface-name connection show uuid-1": "\n",
    "-g ipv4.method connection show uuid-1": "manual\n",
    "-g ipv4.addresses connection show uuid-1": "192.168.7.5/24, 10.0.0.1/8\n",
    "-g ipv4.gateway connection show uuid-1": "192.168.7.1\n",
    "-g ipv4.dns connection show uuid-1": "192.168.7.1,9.9.9.9\n",
};
const FAKES = {
    nmcli: NMCLI,
    timedatectl: {
        show: "Timezone=Europe/Zagreb\nLocalRTC=no\nCanNTP=yes\nNTP=yes\nNTPSynchronized=no\n",
        "list-timezones": "America/New_York\nEurope/Zagreb\nUTC\n",
    },
    hostnamectl: {},
    systemctl: {},
    sshd: { "-T": "port 22\npasswordauthentication yes\n" },
    "ssh-keygen": {},
    arping: { "-V": "arping from iputils 20240905\n" },
    ip: { "-4 -o address show dev eth7 scope global": "2: eth7    inet 192.168.7.5/24 brd 192.168.7.255 scope global eth7\n" },
};

const quote = text => `'${text.replaceAll("'", "'\\''")}'`;

function fakeScript(name, answers, failing) {
    const cases = Object.entries(answers).map(([args, text]) => `${quote(args)}) printf '%s' ${quote(text)} ;;`);
    const fails = failing.filter(([n]) => n === name).map(([, args, text]) => `${quote(args)}) echo ${quote(text)} >&2; exit 1 ;;`);
    // only what changes something is in the log
    return `#!/bin/bash
case "$*" in
    -g* | -t* | show | list-timezones | -T | -V | "-q is-"* | "-4 -o"*) ;;
    *) echo "${name} $*" >> /tmp/log ;;
esac
case "$*" in
${[...fails, ...cases].join("\n")}
esac
`;
}

// Runs the requests one after another in a new container. Returns the answers ({ key:
// value }, and for repeated keys the list in all), and what extra prints at the end.
function run(requests, { answers = {}, failing = [], prepare = "", extra = "", instance = "3-1234-1000" } = {}) {
    const fakes = Object.entries(FAKES)
        .map(([name, list]) => {
            const script = fakeScript(name, { ...list, ...answers[name] }, failing);
            return `cat > /usr/sbin/${name} <<'EOF'\n${script}EOF\nchmod 755 /usr/sbin/${name}; rm -f /usr/bin/${name}`;
        })
        .join("\n");
    const runs = requests
        .map(request => {
            const text = typeof request === "string" ? request : Object.entries(request).map(([k, v]) => `${k}=${v}\n`).join("") + "\n";
            return `printf '%s' ${quote(text)} | /tmp/settings ${quote(instance)} 2>> /tmp/journal; echo "exit $?"; echo '--'`;
        })
        .join("\n");
    const script = `
set -e
tr -d '\\r' < /src/settings > /tmp/settings
chmod 755 /tmp/settings
useradd -u 1000 -m bb3 > /dev/null 2>&1
: > /tmp/log
: > /tmp/journal
${fakes}
${prepare}
set +e
${runs}
echo '== log'
cat /tmp/log
echo '== journal'
cat /tmp/journal
echo '== extra'
${extra}
`;
    const result = spawnSync("docker", ["run", "--rm", "-i", "--network", "none", "-v", `${path.join(REPO, "packaging/bb3-plus")}:/src:ro`, IMAGE, "bash", "-s"], { encoding: "utf8", input: script });
    assert.equal(result.status, 0, `${result.stdout}${result.stderr}`);
    const [out, log, journal, rest] = result.stdout.split(/^== .*\n/m);
    return {
        answers: out
            .split("--\n")
            .slice(0, -1)
            .map(text => {
                const lines = text.trim().split("\n");
                const exit = lines.pop();
                assert.equal(exit, "exit 0", text);
                const entries = lines.map(line => [line.slice(0, line.indexOf("=")), line.slice(line.indexOf("=") + 1)]);
                return Object.assign(Object.fromEntries(entries), { all: entries });
            }),
        log: log.split("\n").filter(line => line),
        journal,
        extra: rest.trim(),
    };
}

const error = answer => [answer.result, answer.message];

test("status", { skip }, () => {
    const { answers, log } = run([{ action: "status" }]);
    const { all, host_name, ...values } = answers[0];
    assert.ok(host_name);
    assert.deepEqual(values, {
        network_device: "eth7",
        network_method: "manual", network_address: "192.168.7.5", network_prefix: "24",
        network_gateway: "192.168.7.1", network_dns: "192.168.7.1",
        time_zone: "Europe/Zagreb", ntp: "1", ntp_synchronized: "0",
        user: "bb3", password: "0", ssh: "1", ssh_password: "1", result: "ok",
    });
    assert.deepEqual(log, []);
});

test("bad requests", { skip }, () => {
    const { answers, log } = run([
        "", "action=\n", "action=reboot\n", "hello\n", "action=status\nA=1\n", `action=status\nx=${"1".repeat(400)}\n`,
        `action=status\n${"a=1\n".repeat(30)}`, { action: "set_ntp", enabled: "yes" }, { action: "set_ssh" }, { action: "set_network", method: "shared" },
        // the empty line ends the request
        "hello=1\n\naction=set_ntp\nenabled=1\n",
    ]);
    for (const answer of answers) {
        assert.deepEqual(error(answer), ["error", "bad request"]);
    }
    assert.deepEqual(log, []);
});

test("network", { skip }, () => {
    const manual = { action: "set_network", method: "manual", address: "192.168.7.20", prefix: "24", gateway: "192.168.7.1", dns: "8.8.8.8" };
    const arping = "arping -q -f -c 2 -w 3 -I eth7 192.168.7.20";
    const { answers, log } = run([manual, { ...manual, gateway: "", dns: "" }, { ...manual, dns: "192.168.7.1" }, { action: "set_network", method: "auto" }], {
        failing: [["arping", arping.slice(7), ""]],
    });
    assert.deepEqual(answers.map(a => a.result), ["ok", "ok", "ok", "ok"]);
    const reapply = "nmcli --wait 10 device reapply eth7";
    const probe = "arping -D -q -c 2 -w 3 -I eth7 192.168.7.20";
    assert.deepEqual(log.filter(line => line !== arping), [
        "nmcli connection modify uuid-1 ipv4.method manual ipv4.addresses 192.168.7.20/24 ipv4.gateway 192.168.7.1 ipv4.dns 8.8.8.8", reapply,
        "nmcli connection modify uuid-1 ipv4.method manual ipv4.addresses 192.168.7.20/24 ipv4.gateway  ipv4.dns ", reapply,
        // the second DNS server stays
        "nmcli connection modify uuid-1 ipv4.method manual ipv4.addresses 192.168.7.20/24 ipv4.gateway 192.168.7.1 ipv4.dns 192.168.7.1 9.9.9.9", reapply,
        "nmcli connection modify uuid-1 ipv4.method auto ipv4.gateway  ipv4.addresses  ipv4.dns ", reapply,
    ]);
    assert.equal(log.filter(line => line === arping).length, 3);

    // another device has the address
    const inUse = ["error", "Another device has this IP address"];
    const used = run([manual]);
    assert.deepEqual(error(used.answers[0]), inUse);
    assert.deepEqual(used.log, [arping]);
    // not the one of the unit
    const own = run([{ ...manual, address: "192.168.7.5" }]);
    assert.equal(own.answers[0].result, "ok");
    assert.ok(!own.log.some(line => line.startsWith("arping")));
    // without an address
    const noAddress = { ip: { "-4 -o address show dev eth7 scope global": "" } };
    assert.equal(run([manual], { answers: noAddress }).answers[0].result, "ok");
    const probed = run([manual], { answers: noAddress, failing: [["arping", probe.slice(7), ""]] });
    assert.deepEqual(error(probed.answers[0]), inUse);
    assert.deepEqual(probed.log, [probe]);

    // another arping, with other options, isn't used
    const other = run([manual], { answers: { arping: { "-V": "" } } });
    assert.equal(other.answers[0].result, "ok");
    assert.ok(!other.log.includes(arping));
});

test("network, values that are not valid", { skip }, () => {
    const manual = { action: "set_network", method: "manual", address: "192.168.7.20", prefix: "24", gateway: "192.168.7.1", dns: "8.8.8.8" };
    const cases = [
        [{ address: "" }, "The IP address is not valid"],
        [{ address: "1.2.3" }, "The IP address is not valid"],
        [{ address: "1.2.3.256" }, "The IP address is not valid"],
        [{ address: "127.0.0.1" }, "The IP address is not valid"],
        [{ address: "224.0.0.1" }, "The IP address is not valid"],
        [{ address: "0.1.2.3" }, "The IP address is not valid"],
        [{ address: "1.2.3.4; reboot" }, "The IP address is not valid"],
        [{ prefix: "0" }, "The subnet mask is not valid"],
        [{ prefix: "31" }, "The subnet mask is not valid"],
        [{ prefix: "-1" }, "The subnet mask is not valid"],
        [{ prefix: "a[$(reboot)]" }, "The subnet mask is not valid"],
        [{ address: "192.168.7.0" }, "The IP address is not valid with this subnet mask"],
        [{ address: "192.168.7.255" }, "The IP address is not valid with this subnet mask"],
        [{ gateway: "192.168.8.1" }, "The gateway is not in the subnet of the IP address"],
        [{ gateway: "x" }, "The gateway is not valid"],
        [{ dns: "dns.example" }, "The DNS server is not valid"],
    ];
    const { answers, log } = run(cases.map(([values]) => ({ ...manual, ...values })));
    assert.deepEqual(answers.map(error), cases.map(([, message]) => ["error", message]));
    assert.deepEqual(log, []);
});

test("network without a cable, without a profile, failing", { skip }, () => {
    const auto = { action: "set_network", method: "auto" };
    const modify = uuid => `nmcli connection modify ${uuid} ipv4.method auto ipv4.gateway  ipv4.addresses  ipv4.dns `;
    const device = "eth7:ethernet:unavailable\n";

    const noCable = run([auto], { answers: { nmcli: { "-t -f DEVICE,TYPE,STATE device": device, "-g GENERAL.CON-UUID device show eth7": "\n", "-g GENERAL.STATE device show eth7": "20 (unavailable)\n" } } });
    assert.equal(noCable.answers[0].result, "ok");
    assert.deepEqual(noCable.log, [modify("uuid-1")]);

    // the profile of another interface isn't used
    const noProfile = run([auto], { answers: { nmcli: { "-t -f DEVICE,TYPE,STATE device": device, "-g GENERAL.CON-UUID device show eth7": "\n", "-g connection.interface-name connection show uuid-1": "eth8\n" } } });
    assert.deepEqual(error(noProfile.answers[0]), ["error", "The network can't be set"]);
    assert.deepEqual(noProfile.log, ["nmcli connection add type ethernet ifname eth7 con-name BB3+ eth7"]);

    const noDevice = run([auto], { answers: { nmcli: { "-t -f DEVICE,TYPE,STATE device": "wlan0:wifi:connected\n" } } });
    assert.deepEqual(error(noDevice.answers[0]), ["error", "There is no wired network interface"]);

    // reapply isn't possible: the connection is activated
    const connected = { nmcli: { "-t -f DEVICE,TYPE,STATE device": "eth7:ethernet:connected\n" } };
    const up = run([auto], { answers: connected, failing: [["nmcli", "--wait 10 device reapply eth7", "Error: no"]] });
    assert.equal(up.answers[0].result, "ok");
    assert.deepEqual(up.log, [modify("uuid-1"), "nmcli --wait 10 device reapply eth7", "nmcli --wait 20 connection up uuid-1"]);

    const failed = run([auto], { answers: connected, failing: [["nmcli", modify("uuid-1").slice(6), "Error: not authorized"]] });
    assert.deepEqual(error(failed.answers[0]), ["error", "The network can't be set: Error: not authorized"]);
});

test("host name", { skip }, () => {
    const set = host_name => ({ action: "set_host_name", host_name });
    const bad = ["", "a b", "-a", "a-", "a.b", "a;b", "123", "a".repeat(64), "ä"];
    const { answers, log, extra } = run([...bad.map(set), set("bb3-lab"), set("BB3")], {
        prepare: "printf '127.0.0.1 localhost\\n127.0.1.1\\told old\\n' > /etc/hosts",
        extra: "cat /etc/hosts; ls /etc/hosts*",
    });
    assert.deepEqual(answers.slice(0, bad.length).map(error), bad.map(() => ["error", "The host name is not valid"]));
    assert.deepEqual(answers.slice(bad.length).map(a => a.result), ["ok", "ok"]);
    assert.deepEqual(log, [
        "hostnamectl set-hostname bb3-lab", "systemctl try-restart avahi-daemon.service",
        "hostnamectl set-hostname BB3", "systemctl try-restart avahi-daemon.service",
    ]);
    assert.equal(extra, "127.0.0.1 localhost\n127.0.1.1 BB3\n/etc/hosts");

    const noLine = run([set("bb3")], { prepare: "printf '127.0.0.1 localhost\\n' > /etc/hosts", extra: "cat /etc/hosts" });
    assert.equal(noLine.extra, "127.0.0.1 localhost\n127.0.1.1 bb3");
});

test("time", { skip }, () => {
    const { answers, log } = run([
        { action: "time_zones" },
        { action: "set_time_zone", time_zone: "America/New_York" },
        { action: "set_time_zone", time_zone: "Europe" },
        { action: "set_time_zone", time_zone: "*" },
        { action: "set_time_zone", time_zone: "../../etc/passwd" },
        { action: "set_ntp", enabled: "0" },
        { action: "set_ntp", enabled: "1" },
        { action: "set_time", time: "2028-02-29 23:59:58" },
        { action: "set_time", time: "2027-02-29 00:00:00" },
        { action: "set_time", time: "tomorrow" },
        { action: "set_time", time: "2027-01-01 25:00:00" },
    ], { failing: [["timedatectl", "set-ntp 1", "Failed to set ntp: no"]] });
    assert.deepEqual(answers[0].all, [["time_zone", "America/New_York"], ["time_zone", "Europe/Zagreb"], ["time_zone", "UTC"], ["result", "ok"]]);
    const unknown = ["error", "Unknown time zone"], time = ["error", "The time is not valid"], ok = ["ok", undefined];
    assert.deepEqual(answers.slice(1).map(error), [ok, unknown, unknown, unknown, ok, ["error", "The network time can't be switched: Failed to set ntp: no"], ok, time, time, time]);
    assert.deepEqual(log, ["timedatectl set-timezone America/New_York", "timedatectl set-ntp 0", "timedatectl set-ntp 1", "timedatectl set-time 2028-02-29 23:59:58"]);
});

test("password", { skip }, () => {
    const set = (password, current) => ({ action: "set_password", password, ...(current === undefined ? {} : { current }) });
    const check = password => `printf '%s\\n%s\\n' "$(getent shadow bb3 | cut -d : -f 2)" ${quote(password)} | perl -e 'chomp(my $h = <STDIN>); chomp(my $p = <STDIN>); print crypt($p, $h) eq $h ? "yes\\n" : "no\\n"'`;
    const first = "a$b:c'd\"e\\f g ";
    const { answers, log, journal, extra } = run([
        set("1234567"), set("1".repeat(65)), set("abcdefg\u0007h"),
        set(first), { action: "status" },
        // the current one is needed from now on
        set("87654321"), set("87654321", "wrong"), set("87654321", first), set("12345678", first),
    ], { extra: `${check("87654321")}; ${check(first)}; getent shadow root | cut -d : -f 2` });
    const wrong = ["error", "The current password is wrong"], ok = ["ok", undefined];
    assert.deepEqual(answers.map(error), [["error", "The password is too short"], ["error", "The password is too long"], ["error", "The password is not valid"], ok, ok, wrong, wrong, ok, wrong]);
    assert.equal(answers[4].password, "1");
    assert.equal(extra, "yes\nno\n*");
    assert.deepEqual(log, []);
    for (const text of ["1234567", "87654321", "a$b", "wrong\n"]) {
        assert.ok(!journal.replaceAll("is wrong", "").includes(text), journal);
    }

    // a locked account, and one without a password at all
    for (const hash of ["!", "*", "!$y$j9T$abc", ""]) {
        const { answers } = run([{ action: "status" }, set("12345678")], { prepare: `sed -i 's|^bb3:[^:]*:|bb3:${hash}:|' /etc/shadow` });
        assert.equal(answers[0].password, "0", hash);
        assert.equal(answers[1].result, "ok", hash);
    }

    // of no other user
    for (const instance of ["3-1234-0", "3-1234-4711", "x", ""]) {
        const { answers } = run([set("12345678")], { instance });
        assert.deepEqual(error(answers[0]), ["error", "The user is not known"], instance);
    }
});

test("SSH", { skip }, () => {
    const set = enabled => ({ action: "set_ssh", enabled });
    const { answers, log } = run([set("1"), set("0")]);
    assert.deepEqual(answers.map(a => a.result), ["ok", "ok"]);
    assert.deepEqual(log, ["ssh-keygen -A", "systemctl enable --now ssh.service", "systemctl disable --now ssh.service", "systemctl disable --now ssh.socket"]);

    const off = run([{ action: "status" }, set("0")], {
        answers: { sshd: { "-T": "passwordauthentication no\n" } },
        failing: ["ssh.service", "ssh.socket"].flatMap(unit => ["is-active", "is-enabled"].map(verb => ["systemctl", `-q ${verb} ${unit}`, "no"])),
    });
    assert.deepEqual([off.answers[0].ssh, off.answers[0].ssh_password], ["0", "0"]);
    assert.deepEqual(off.log, ["systemctl disable --now ssh.service"]);

    const none = run([{ action: "status" }, set("1")], { prepare: "rm /usr/sbin/sshd" });
    assert.equal(none.answers[0].ssh, undefined);
    assert.deepEqual(error(none.answers[1]), ["error", "SSH is not installed"]);
});
