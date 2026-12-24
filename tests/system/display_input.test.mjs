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

// The input of a remote GUI (DISPlay:TOUCh, :ENCoder, :ENCoder:SWITch,
// :SWITch), on the push port as EEZ Studio sends it and on the SCPI port: the
// MQTT settings of encoder_gui.test.mjs changed only with these commands. A
// tap is a press and a release sent at once (BB3+ reads one state per frame,
// the tap is not lost). What a closed connection pressed is released. The
// notifications bar of the main page shows an icon while the display is
// streamed, in the "on" color for 3 s after remote input.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { INTERNAL_PAGE, MENU_SETTINGS, PAGE, activePage, showAllOnMainPage, waitForGui } from "../lib/gui.mjs";
import { DisplayImage, PushClient } from "../lib/push.mjs";

const options = { simOnly: true };

// display coordinates (as encoder_gui.test.mjs): the MQTT tile of the
// settings, the MQTT switch and the Set button of the page bar
const SETTINGS_MQTT = [693, 59];
const MQTT_SWITCH = [735, 71];
const PAGE_SET = [697, 452];

const SCPI_ERROR_DATA_OUT_OF_RANGE = -222;

const connect = bb3 => PushClient.connect(bb3.host, bb3.sim.pushPort);

// a command line on the push port, no SCPI error
async function command(push, line) {
    assert.deepEqual(await push.command(line), [], line);
}

// a press and a release at once, then the page changes
async function tap(push, [x, y]) {
    await command(push, `DISP:TOUC ${x},${y},1`);
    await command(push, `DISP:TOUC ${x},${y},0`);
    await sleep(1000);
}

async function clickUserSwitch(push, n) {
    await command(push, `DISP:SWIT ${n},1`);
    await command(push, `DISP:SWIT ${n},0`);
    await sleep(1000);
}

// one step, slow (the encoder steps by the precision of the field)
async function turn(push, steps) {
    for (let i = 0; i < Math.abs(steps); i++) {
        await command(push, `DISP:ENC ${Math.sign(steps)}`);
        await sleep(400);
    }
}

async function clickEncoder(push) {
    await command(push, "DISP:ENC:SWIT 1");
    await command(push, "DISP:ENC:SWIT 0");
    await sleep(400);
}

// the [mqtt] properties of the saved configuration
function mqttConfig(stateDir) {
    const text = fs.readFileSync(path.join(stateDir, "storage", "config.txt"), "utf8");
    const result = {};
    let group = "";
    for (const line of text.split("\n")) {
        const groupMatch = line.match(/^\[(\w+)\]/);
        if (groupMatch) {
            group = groupMatch[1];
        } else if (group === "mqtt") {
            const property = line.trim().match(/^(\w+)=(.*)$/);
            if (property) {
                result[property[1]] = property[2];
            }
        }
    }
    return result;
}

// the saved MQTT configuration once MQTT is enabled
async function enabledMqttConfig(bb3) {
    let config = {};
    for (let i = 0; i < 20; i++) {
        config = mqttConfig(bb3.sim.stateDir);
        if (config.enabled === "1") {
            break;
        }
        await sleep(250);
    }
    return config;
}

test("remote input: a user switch, taps, the encoder and its switch change the MQTT settings", options, async bb3 => {
    const push = await connect(bb3);
    try {
        await waitForGui(bb3);

        // user switch 1: the main menu
        await clickUserSwitch(push, 1);
        await tap(push, MENU_SETTINGS);
        await tap(push, SETTINGS_MQTT);
        // the fields are shown while MQTT is on
        await tap(push, MQTT_SWITCH);

        // the first number field has the focus: Port 1883 -> 1884
        await turn(push, 1);
        // the next number field: Period 15 -> 15.2 (s), in steps of its precision
        await clickEncoder(push);
        await turn(push, 2);

        await tap(push, PAGE_SET);

        const config = await enabledMqttConfig(bb3);
        assert.equal(config.enabled, "1");
        assert.equal(config.port, "1884");
        assert.ok(Math.abs(parseFloat(config.period) - 15.2) < 1e-4, `period ${config.period}`);
        assert.deepEqual(await bb3.errors(), []);
    } finally {
        push.close();
    }
});

// A press of more than 1 s is a long press (no click, no action at the
// release), so the result doesn't depend on how soon after the close BB3+
// releases. The next click of another connection works only if the press was
// released: a click while it stays pressed has no press and its release ends
// the long press.
test("remote input: what a closed connection pressed is released", options, async bb3 => {
    await waitForGui(bb3);
    const clicks = await connect(bb3);
    try {
        // user switch 1 held (the long press opens the list of its actions),
        // the connection closes
        const first = await connect(bb3);
        await command(first, "DISP:SWIT 1,1");
        await sleep(1500);
        first.close();
        await sleep(500);
        assert.equal(await activePage(bb3), INTERNAL_PAGE.SELECT_FROM_ENUM);
        // a click closes the list, the next one opens the main menu
        await clickUserSwitch(clicks, 1);
        assert.equal(await activePage(bb3), PAGE.MAIN);
        await clickUserSwitch(clicks, 1);

        // the Settings tile held, the connection closes
        const second = await connect(bb3);
        await command(second, `DISP:TOUC ${MENU_SETTINGS[0]},${MENU_SETTINGS[1]},1`);
        await sleep(1500);
        second.close();
        await sleep(500);
        // the settings
        await tap(clicks, MENU_SETTINGS);
    } finally {
        clicks.close();
    }

    // the rest on the SCPI port
    for (const [x, y] of [SETTINGS_MQTT, MQTT_SWITCH, PAGE_SET]) {
        await bb3.write(`DISP:TOUC ${x},${y},1`);
        await bb3.write(`DISP:TOUC ${x},${y},0`);
        await sleep(1000);
    }

    const config = await enabledMqttConfig(bb3);
    assert.equal(config.enabled, "1");
});

test("remote input: the parameters", options, async bb3 => {
    // before the GUI shows the display a touch is error -200
    await waitForGui(bb3);

    for (const command of [
        "DISP:TOUC -1,0,1",
        "DISP:TOUC 800,0,1",
        "DISP:TOUC 0,-1,1",
        "DISP:TOUC 0,480,1",
        "DISP:ENC -101",
        "DISP:ENC 101",
        "DISP:SWIT 0,1",
        "DISP:SWIT 5,1"
    ]) {
        await bb3.expectError(command, SCPI_ERROR_DATA_OUT_OF_RANGE);
    }

    // the corners of the display, released; the longest turns (the main
    // page has no encoder field)
    await bb3.write("DISP:TOUC 0,0,0");
    await bb3.write("DISP:TOUC 799,479,0");
    await bb3.write("DISP:ENC 100");
    await bb3.write("DISP:ENC -100");
    await bb3.write("DISP:ENC:SWIT OFF");
    await bb3.write("DISP:SWIT 4,OFF");
    assert.deepEqual(await bb3.errors(), []);
});

// the remote display icon of the notifications bar (page main, x 640, 40 x 39)
const ICON_RECT = { x: 640, y: 0, w: 40, h: 39 };

// The pixels of the icon in the image of the display frames: their number and
// their average color (the pixels that differ from the background, the top
// left pixel of the rectangle).
function iconPixels(push) {
    const image = new DisplayImage();
    for (const frame of push.displayFrames()) {
        image.apply(frame);
    }
    const pixel = (x, y) => {
        const i = (y * image.width + x) * 3;
        return [image.pixels[i], image.pixels[i + 1], image.pixels[i + 2]];
    };
    const background = pixel(ICON_RECT.x, ICON_RECT.y);
    let count = 0;
    const sum = [0, 0, 0];
    for (let y = ICON_RECT.y; y < ICON_RECT.y + ICON_RECT.h; y++) {
        for (let x = ICON_RECT.x; x < ICON_RECT.x + ICON_RECT.w; x++) {
            const color = pixel(x, y);
            if (color.reduce((d, c, i) => d + Math.abs(c - background[i]), 0) > 120) {
                count++;
                color.forEach((c, i) => (sum[i] += c));
            }
        }
    }
    return { count, color: sum.map(c => Math.round(c / Math.max(count, 1))) };
}

test("remote display: the icon of the notifications bar", { ...options, beforeStart: showAllOnMainPage() }, async bb3 => {
    const push = await connect(bb3);
    try {
        // the main page
        await waitForGui(bb3);
        await command(push, "SUBS:DISP 30");
        await sleep(1000);
        const viewed = iconPixels(push);
        assert.ok(viewed.count > 40, `viewed: ${viewed.count} icon pixels`);

        // remote input (a release of a user switch that isn't pressed: no
        // click): the "on" color for 3 s
        await command(push, "DISP:SWIT 4,0");
        await sleep(500);
        const controlled = iconPixels(push);
        assert.ok(controlled.count > 40, `controlled: ${controlled.count} icon pixels`);
        const difference = controlled.color.reduce((d, c, i) => d + Math.abs(c - viewed.color[i]), 0);
        assert.ok(difference > 60, `controlled: color ${controlled.color}, viewed ${viewed.color}`);

        await sleep(3500);
        assert.deepEqual(iconPixels(push).color, viewed.color);
    } finally {
        push.close();
    }
});
