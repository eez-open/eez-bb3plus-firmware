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

// The settings of Linux (src/bb3/os_settings) on the display, with a fake service
// (lib/fake-settings.mjs). The real one is tested in tests/packaging/settings.test.mjs.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";
import { fileURLToPath } from "node:url";

import { newRunDir, test } from "../lib/bb3test.mjs";
import { DISPLAY_X, DISPLAY_Y, MENU_SETTINGS, enterOnKeypad, openMainMenu, touch } from "../lib/gui.mjs";
import { Scpi } from "../lib/scpi.mjs";

const FAKE = fileURLToPath(new URL("../lib/fake-settings.mjs", import.meta.url));

// display coordinates
const SETTINGS_ETHERNET = [498, 59];
const SETTINGS_DATE_TIME = [106, 263];
// the rows of the first group of a settings page
const row = i => [400, 71 + 65 * i];
const STATUS_SET = [697, 452];
const STATUS_BACK = [30, 452];
const DIALOG_YES = [556, 284];
const DIALOG_NO = [306, 284];
// the Ethernet settings page
const IP_SETTINGS = row(1);
const IP_ADDRESS = row(2);
const SUBNET_MASK = row(3);
const GATEWAY = row(4);
const DNS_SERVER = row(5);
const CHOICE_FIXED = [700, 261];
// scrolled to the end
const HOST_NAME = [400, 74];
const PASSWORD = [400, 314];
const SSH = [735, 379];
// the Set date and time page
const NETWORK_TIME = [735, 71];
const DATE = row(1);
const TIME = row(2);
const TIME_ZONE = row(3);
// the page with the time zones: two columns
const zone = i => [i % 2 === 0 ? 100 : 500, 40 + 64 * Math.floor(i / 2)];

const NUMERIC_KEYPAD_BACKSPACE = [541, 161];

// the text keypad: digits only
const textKey = ch => [50 + 19 + 67 * "1234567890".indexOf(ch) + 29, 150];
const TEXT_KEYPAD_OK = [678, 406];
const TEXT_KEYPAD_CANCEL = [558, 406];

const STATE = {
    user: "bb3", password: "0", ssh: "0", ssh_password: "1", host_name: "bb3plus",
    network_device: "eth0", network_method: "auto", time_zone: "Europe/City_30", ntp: "1", ntp_synchronized: "1",
};

// the options of a test, with its own files
let count = 0;
function options(state = {}) {
    const dir = path.join(newRunDir({ all: false }), `os-settings-${++count}`);
    fs.mkdirSync(dir, { recursive: true });
    const stateFile = path.join(dir, "state");
    const logFile = path.join(dir, "log");
    fs.writeFileSync(stateFile, JSON.stringify({ ...STATE, ...state }));
    fs.writeFileSync(logFile, "");
    const quote = text => `"${text}"`;
    return {
        slots: {},
        simOnly: true,
        env: { EEZ_BB3_SETTINGS_COMMAND: [process.execPath, FAKE, stateFile, logFile].map(quote).join(" ") },
        stateFile,
        logFile,
    };
}

function settingsTest(name, state, func) {
    const opts = options(state);
    const { stateFile, logFile, ...rest } = opts;
    test(name, rest, async bb3 => {
        await openMainMenu(bb3);
        await touch(bb3, MENU_SETTINGS);
        // the status is being read
        await sleep(1500);
        const taken = () => fs.readFileSync(logFile, "utf8").split("\n").filter(line => line).map(line => JSON.parse(line));
        await func(bb3, {
            // the requests until now
            taken,
            // the next request
            request: async (n, timeout = 5000) => {
                for (const end = Date.now() + timeout; ;) {
                    const list = taken();
                    if (list.length > n) {
                        return list[n];
                    }
                    assert.ok(Date.now() < end, `request ${n} expected: ${JSON.stringify(list)}`);
                    await sleep(50);
                }
            },
            setState: values => fs.writeFileSync(stateFile, JSON.stringify({ ...JSON.parse(fs.readFileSync(stateFile, "utf8")), ...values })),
        });
    });
}

// The page scrolls up by a slow drag of the finger, times times. At the end of
// the page a drag up is the swipe back to the main page: these drags are
// shorter than half of the display and no flick, so that swipe comes back.
async function scrollUp(bb3, x, times) {
    for (let i = 0; i < times; i++) {
        await bb3.write(`SIMU:TOUCH ${x + DISPLAY_X},${400 + DISPLAY_Y},${x + DISPLAY_X},${180 + DISPLAY_Y},1100`);
        await sleep(1700);
    }
}

async function scrollToEnd(bb3) {
    await scrollUp(bb3, 300, 4);
}

// shorter than touch
async function press(bb3, [x, y]) {
    await bb3.write(`SIMU:TOUCH ${x + DISPLAY_X},${y + DISPLAY_Y}`);
    await sleep(400);
}

// the keypad begins with the address of now: up to 15 characters
async function enterAddress(bb3, text) {
    for (let i = 0; i < "255.255.255.255".length; i++) {
        await press(bb3, NUMERIC_KEYPAD_BACKSPACE);
    }
    await enterOnKeypad(bb3, text);
}

async function enterText(bb3, text) {
    for (const ch of text) {
        await press(bb3, textKey(ch));
    }
    await touch(bb3, TEXT_KEYPAD_OK);
}

settingsTest("a fixed address", {}, async (bb3, { taken, request, setState }) => {
    await touch(bb3, SETTINGS_ETHERNET);
    await touch(bb3, IP_SETTINGS);
    await touch(bb3, CHOICE_FIXED);
    // it begins with the addresses of the computer, if it has them
    for (const [field, address] of [[IP_ADDRESS, "10.1.2.3"], [SUBNET_MASK, "255.255.255.0"], [GATEWAY, "0.0.0.0"], [DNS_SERVER, "0.0.0.0"]]) {
        await touch(bb3, field);
        await enterAddress(bb3, address);
    }
    assert.deepEqual(taken(), []);

    // an error: the page stays as it is
    setState({ fail: { set_network: "The gateway is not valid" } });
    await touch(bb3, STATUS_SET);
    const expected = { action: "set_network", method: "manual", address: "10.1.2.3", prefix: "24", gateway: "", dns: "" };
    assert.deepEqual(await request(0), expected);
    await sleep(2000);
    setState({ fail: undefined });
    // closes the message
    await touch(bb3, [400, 240]);

    await touch(bb3, STATUS_SET);
    assert.deepEqual(await request(1), expected);
    await sleep(2000);
    // the connection could be one of the old address, it is closed
    await assert.rejects(bb3.query("*IDN?"));
    bb3 = await Scpi.connect(bb3.host, bb3.port);
    assert.match(await bb3.query("*IDN?"), /BB3/);

    // the page is closed, opened again it has the fixed address
    await touch(bb3, SETTINGS_ETHERNET);
    await touch(bb3, IP_SETTINGS);
    await touch(bb3, [700, 205]);
    await touch(bb3, STATUS_SET);
    assert.deepEqual(await request(2), { action: "set_network", method: "auto" });
    await sleep(2000);
    bb3 = await Scpi.connect(bb3.host, bb3.port);
    bb3._send("SIMU:EXIT\n");
});

settingsTest("host name", {}, async (bb3, { request }) => {
    await touch(bb3, SETTINGS_ETHERNET);
    await scrollToEnd(bb3);
    await touch(bb3, HOST_NAME);
    await enterText(bb3, "2");
    await touch(bb3, STATUS_SET);
    assert.deepEqual(await request(0), { action: "set_host_name", host_name: "bb3plus2" });
});

settingsTest("password", {}, async (bb3, { taken, request }) => {
    await touch(bb3, SETTINGS_ETHERNET);
    await scrollToEnd(bb3);

    // too short
    await touch(bb3, PASSWORD);
    await enterText(bb3, "1234567");
    await touch(bb3, [400, 240]);
    await enterText(bb3, "8");
    // another one
    await enterText(bb3, "1234567");
    await touch(bb3, [400, 240]);
    assert.deepEqual(taken(), []);

    await touch(bb3, PASSWORD);
    await enterText(bb3, "12345678");
    await enterText(bb3, "12345678");
    assert.deepEqual(await request(0), { action: "set_password", current: "", password: "12345678" });
    await sleep(2000);
    await touch(bb3, [400, 240]);

    // the current one is needed now
    await touch(bb3, PASSWORD);
    await enterText(bb3, "12345678");
    await enterText(bb3, "87654321");
    await enterText(bb3, "87654321");
    assert.deepEqual(await request(1), { action: "set_password", current: "12345678", password: "87654321" });
    await sleep(2000);
    await touch(bb3, [400, 240]);

    await touch(bb3, PASSWORD);
    await touch(bb3, TEXT_KEYPAD_CANCEL);
    assert.equal(taken().length, 2);
});

settingsTest("SSH", {}, async (bb3, { taken, request }) => {
    await touch(bb3, SETTINGS_ETHERNET);
    await scrollToEnd(bb3);
    await touch(bb3, SSH);
    await touch(bb3, DIALOG_NO);
    assert.deepEqual(taken(), []);
    await touch(bb3, SSH);
    await touch(bb3, DIALOG_YES);
    assert.deepEqual(await request(0), { action: "set_ssh", enabled: "1" });
    await sleep(2000);
    await touch(bb3, SSH);
    await touch(bb3, DIALOG_YES);
    assert.deepEqual(await request(1), { action: "set_ssh", enabled: "0" });
});

settingsTest("date and time", {}, async (bb3, { taken, request }) => {
    await touch(bb3, SETTINGS_DATE_TIME);
    // only shown while the time comes from the network
    await touch(bb3, DATE);
    await touch(bb3, TIME);
    await touch(bb3, NETWORK_TIME);
    assert.deepEqual(await request(0), { action: "set_ntp", enabled: "0" });
    await sleep(2000);

    await touch(bb3, DATE);
    await enterOnKeypad(bb3, "2028");
    await enterOnKeypad(bb3, "2");
    await enterOnKeypad(bb3, "29");
    const date = await request(1);
    assert.equal(date.action, "set_time");
    assert.match(date.time, /^2028-02-29 \d\d:\d\d:\d\d$/);
    await sleep(2000);

    await touch(bb3, TIME);
    await enterOnKeypad(bb3, "7");
    await enterOnKeypad(bb3, "5");
    const time = await request(2);
    assert.equal(time.action, "set_time");
    assert.match(time.time, /^20\d\d-\d\d-\d\d 07:05:00$/);
    await sleep(2000);

    // February has no 30th
    await touch(bb3, DATE);
    await enterOnKeypad(bb3, "2027");
    await enterOnKeypad(bb3, "2");
    await enterOnKeypad(bb3, "29");
    await sleep(1000);
    assert.equal(taken().length, 3);
});

settingsTest("time zone", {}, async (bb3, { taken, request }) => {
    await touch(bb3, SETTINGS_DATE_TIME);
    await touch(bb3, TIME_ZONE);
    assert.deepEqual(await request(0), { action: "time_zones" });
    await sleep(2000);
    // Africa, America, Asia, Europe, UTC
    await touch(bb3, zone(1));
    // back to the regions
    await touch(bb3, STATUS_BACK);
    await touch(bb3, zone(3));
    // 41 places, the end of the list: the 41st is alone in its line, the 6th on the display
    await scrollUp(bb3, 300, 16);
    await touch(bb3, zone(10));
    assert.deepEqual(await request(1), { action: "set_time_zone", time_zone: "Europe/Zagreb" });
    assert.equal(taken().length, 2);
    await sleep(2000);

    await touch(bb3, TIME_ZONE);
    await request(2);
    await sleep(2000);
    await touch(bb3, zone(4));
    assert.deepEqual(await request(3), { action: "set_time_zone", time_zone: "UTC" });
});

// The encoder scrolls the list of a page without a field: in the simulator a
// negative count (the mouse wheel turned toward the user) toward the end.
async function turn(bb3, detents) {
    await bb3.write(`SIMU:ENC ${detents}`);
    await sleep(500);
}

settingsTest("time zone, scrolled with the encoder", {}, async (bb3, { request }) => {
    await touch(bb3, SETTINGS_DATE_TIME);
    await touch(bb3, TIME_ZONE);
    await request(0);
    await sleep(2000);
    await touch(bb3, zone(3));
    // by lines of two places (the position is in the data of the grid)
    await turn(bb3, -3);
    await turn(bb3, 1);
    await touch(bb3, zone(1));
    assert.deepEqual(await request(1), { action: "set_time_zone", time_zone: "Europe/City_05" });
});

settingsTest("host name, scrolled with the encoder", {}, async (bb3, { request }) => {
    await touch(bb3, SETTINGS_ETHERNET);
    // a scrolling container, stops at the end
    await turn(bb3, -20);
    await touch(bb3, HOST_NAME);
    await enterText(bb3, "2");
    await touch(bb3, STATUS_SET);
    assert.deepEqual(await request(0), { action: "set_host_name", host_name: "bb3plus2" });
});

test("only shown without the service", { slots: {}, simOnly: true }, async bb3 => {
    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await touch(bb3, SETTINGS_ETHERNET);
    // MAC, IP address, ..., SCPI port: the second row isn't a choice
    await touch(bb3, row(1));
    await touch(bb3, [400, 71 + 65 * 2]);
    await touch(bb3, STATUS_BACK);
    await touch(bb3, SETTINGS_DATE_TIME);
    await touch(bb3, NETWORK_TIME);
    await touch(bb3, STATUS_BACK);
    assert.equal(await bb3.query("SYST:ERR?"), '0,"No error"');
});
