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

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { MENU_SETTINGS, openMainMenu, touch } from "../lib/gui.mjs";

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
