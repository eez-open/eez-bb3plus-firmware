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

// The encoder on the MQTT settings page (SIMUlator:ENCoder): the text fields
// (Host, Username, Password) don't take the encoder focus, the number fields
// (Port, Period) are changed in the steps and in the range of their Input
// widget, though their data (native) has no min, max and precision. Before,
// a turn on Host set a number into the string data (crash) and a turn on
// Port set it to 0 for good (min = max = 0).
//
// The lists in the encoder focus chain (DCP405+ trigger settings): the
// presses go through the number fields, then to the scrolling container, then
// back to the first field; a turn scrolls the container with the focus and
// changes no field. The focused container shows its scroll indicator twice as
// thick (6 px instead of 3 px, read from the display over the push port). On
// a page with only a list (Ethernet settings) the list scrolls with the
// encoder without showing the focus.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { MENU_MODULE_SETTINGS, MENU_SETTINGS, enterOnKeypad, openMainMenu, touch } from "../lib/gui.mjs";
import { DisplayImage, PushClient } from "../lib/push.mjs";

// The display image over the push port, once it hasn't changed for 500 ms.
async function displayImage(push) {
    let count = -1;
    let changedAt = Date.now();
    for (const start = Date.now(); Date.now() - start < 10000; ) {
        const frames = push.displayFrames();
        if (frames.length !== count) {
            count = frames.length;
            changedAt = Date.now();
        } else if (count > 0 && Date.now() - changedAt >= 500) {
            const image = new DisplayImage();
            for (const frame of frames) {
                image.apply(frame);
            }
            return image;
        }
        await sleep(50);
    }
    assert.fail("the display keeps changing");
}

const pixel = (image, x, y) => image.pixels.readUIntBE((y * image.width + x) * 3, 3);

// The scroll indicator at the right edge of a list as wide as the display:
// its first row and its thickness there (the pixels from x = 788 on that
// differ from the background at x = 790 when the indicator is thin).
function scrollIndicator(image) {
    for (let y = 0; y < image.height; y++) {
        const background = pixel(image, 788, y);
        if (pixel(image, 796, y) !== background) {
            let thickness = 0;
            for (let x = 788; x < 800; x++) {
                if (pixel(image, x, y + 4) !== background) {
                    thickness++;
                }
            }
            return { top: y, thickness };
        }
    }
    return { top: -1, thickness: 0 };
}

// display coordinates: the MQTT tile of the settings, the MQTT switch and the
// Set button of the page bar
const SETTINGS_MQTT = [693, 59];
const MQTT_SWITCH = [735, 71];
const PAGE_SET = [697, 452];

// one detent, slow (the encoder steps by the precision of the field)
async function turn(bb3, detents) {
    for (let i = 0; i < Math.abs(detents); i++) {
        await bb3.write(`SIMU:ENC ${Math.sign(detents)}`);
        await sleep(400);
    }
}

async function click(bb3) {
    await bb3.write("SIMU:ENC 0,ON");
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

test("MQTT settings: the encoder changes Port and Period, not the text fields", { simOnly: true }, async bb3 => {
    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await touch(bb3, SETTINGS_MQTT);
    // the fields are shown while MQTT is on
    await touch(bb3, MQTT_SWITCH);

    // the first number field has the focus: Port 1883 -> 1884
    await turn(bb3, 1);
    // the next number field: Period 15 -> 15.2 (s), in steps of its precision
    await click(bb3);
    await turn(bb3, 2);

    await touch(bb3, PAGE_SET);

    let config = {};
    for (let i = 0; i < 20; i++) {
        config = mqttConfig(bb3.sim.stateDir);
        if (config.enabled === "1") {
            break;
        }
        await sleep(250);
    }
    assert.equal(config.enabled, "1");
    assert.equal(config.port, "1884");
    assert.ok(Math.abs(parseFloat(config.period) - 15.2) < 1e-4, `period ${config.period}`);
    // (a string is saved in quotes)
    assert.equal(config.host, '""');

    // the simulator is still there
    assert.ok((await bb3.query("*IDN?")).length > 0);
    assert.deepEqual(await bb3.errors(), []);
});

// display coordinates: the Trigger tile of the DCP405+ settings; the Voltage
// row of the trigger settings scrolled to the end (Trigger mode there before)
const DCP_TRIGGER = [493, 80];
const VOLTAGE_SCROLLED = [400, 54];

test("DCP405+ trigger settings: the presses go through the fields, then to the list", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    await push.command("SUBS:DISP 30");
    await bb3.write("INST:SEL CH1");
    // the fields of the step: voltage, voltage ramp, current, current ramp, output delay
    await bb3.write("VOLT:MODE STEP");
    await bb3.write("CURR:MODE STEP");
    await openMainMenu(bb3);
    await touch(bb3, MENU_MODULE_SETTINGS[1]);
    await touch(bb3, DCP_TRIGGER);
    // the first field has the focus: the indicator of the container is thin
    assert.equal(scrollIndicator(await displayImage(push)).thickness, 3);

    // past the five fields: the scrolling container (its indicator twice as
    // thick), a turn scrolls it to the end (in the simulator a negative count)
    // and changes no field
    for (let i = 0; i < 5; i++) {
        await click(bb3);
    }
    assert.equal(scrollIndicator(await displayImage(push)).thickness, 6);
    push.close();
    await turn(bb3, -2);
    assertNear(await bb3.queryFloat("VOLT:TRIG?"), 0);
    assertNear(await bb3.queryFloat("CURR:TRIG?"), 0);
    assertNear(await bb3.queryFloat("OUTP:DEL:DUR?"), 0);

    // after the list the first field again
    await click(bb3);
    await turn(bb3, 1);
    assertNear(await bb3.queryFloat("VOLT:TRIG?"), 0.005);

    // the container stayed scrolled: the focused Voltage field is up there, a
    // touch on it opens the keypad (in mV for 5 mV)
    await touch(bb3, VOLTAGE_SCROLLED);
    await enterOnKeypad(bb3, "100");
    assertNear(await bb3.queryFloat("VOLT:TRIG?"), 0.1);
    assert.deepEqual(await bb3.errors(), []);
});

// display coordinates: the Ethernet tile of the settings
const SETTINGS_ETHERNET = [498, 59];

test("Ethernet settings: the only list scrolls with the encoder, its focus isn't shown", { slots: {}, simOnly: true }, async bb3 => {
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    await push.command("SUBS:DISP 30");
    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await touch(bb3, SETTINGS_ETHERNET);
    const start = scrollIndicator(await displayImage(push));
    assert.equal(start.thickness, 3);

    // a turn scrolls the container (the indicator goes down), still thin
    await turn(bb3, -1);
    const scrolled = scrollIndicator(await displayImage(push));
    assert.ok(scrolled.top > start.top, `indicator at ${scrolled.top}, before ${start.top}`);
    assert.equal(scrolled.thickness, 3);

    // a press has no other widget to move the focus to
    await click(bb3);
    assert.equal(scrollIndicator(await displayImage(push)).thickness, 3);
    push.close();
    assert.deepEqual(await bb3.errors(), []);
});
