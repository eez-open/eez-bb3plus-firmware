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

// The choices of the settings pages are Dropdown widgets: the data is the
// index of the option, the options are a project constant (TRIGGER_SOURCES,
// IO_PIN_FUNCTIONS, DATE_TIME_FORMATS) or native. The action of the user
// switch is chosen in a popup with the items of USER_SWITCH_ACTIONS.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { MENU_IO, MENU_SETTINGS, MENU_TRIGGER, PAGE, USER_SWITCH_4, openMainMenu, touch, touchWindow, waitForPage } from "../lib/gui.mjs";

// the page of the list of a Dropdown and of the popup (the framework's
// INTERNAL_PAGE_ID_SELECT_FROM_ENUM)
const SELECT_PAGE = 32001;

// display coordinates
const SETTINGS_DATE_TIME = [106, 263];
const STATUS_SET = [697, 452];

// the list of a Dropdown: the items are 56 px apart, the list is below the
// widget or as high as it fits
const TRIGGER_SOURCE = [666, 71];
const triggerSource = i => [688, 133 + 56 * i];
// DIN2: None, Input, Inhibit, System trigger, DLOG trigger
const DIN2_FUNCTION = [256, 136];
const din2Function = i => [250, 189 + 56 * i];
const DATE_TIME_FORMAT = [646, 331];
const dateTimeFormat = i => [663, 245 + 56 * i];
// the popup of the user switch, in the middle of the display
const userSwitchAction = i => [400, 45 + 56 * i];

const options = { slots: {}, simOnly: true };

// a page opened from the main menu
async function openFromMenu(bb3, tile) {
    await openMainMenu(bb3);
    await touch(bb3, tile);
}

// a page opened from the System Settings
async function openSettings(bb3, settings) {
    await openFromMenu(bb3, MENU_SETTINGS);
    await touch(bb3, settings);
}

// selects the item of the list that the touch on the widget opens
async function select(bb3, widget, item) {
    await touch(bb3, widget);
    assert.equal(await bb3.queryInt("DEBU:PAGE?"), SELECT_PAGE);
    await touch(bb3, item);
    assert.notEqual(await bb3.queryInt("DEBU:PAGE?"), SELECT_PAGE);
}

// the value of the key in the section of /config.txt, once BB3+ has saved it
async function configValue(bb3, section, key, expected, timeoutMs = 5000) {
    const file = path.join(bb3.sim.stateDir, "storage", "config.txt");
    let value;
    for (const end = Date.now() + timeoutMs; ;) {
        let inSection = false;
        value = undefined;
        for (const line of fs.readFileSync(file, "utf8").split(/\r?\n/)) {
            const header = /^\[(.*)\]$/.exec(line.trim());
            if (header) {
                inSection = header[1] === section;
            } else if (inSection) {
                const [name, ...rest] = line.trim().split("=");
                if (name === key) {
                    value = rest.join("=");
                }
            }
        }
        if (value === expected || Date.now() > end) {
            return value;
        }
        await sleep(100);
    }
}

test("trigger source: a Dropdown of the trigger sources", options, async bb3 => {
    await openFromMenu(bb3, MENU_TRIGGER);
    // Bus, Immediate, Manual, Pin1, Pin2, Pin3
    await select(bb3, TRIGGER_SOURCE, triggerSource(2));
    // the page keeps the change until it is set
    assert.equal(await bb3.query("TRIG:SOUR?"), "IMM");
    await touch(bb3, STATUS_SET);
    assert.equal(await bb3.query("TRIG:SOUR?"), "MAN");

    // a pin: the input becomes the system trigger
    await touch(bb3, MENU_TRIGGER);
    await select(bb3, TRIGGER_SOURCE, triggerSource(3));
    await touch(bb3, STATUS_SET);
    assert.equal(await bb3.query("TRIG:SOUR?"), "PIN1");
    assert.equal(await bb3.query("SYST:DIG:PIN1:FUNC?"), "SYST");

    // after a change by SCPI
    await bb3.write("TRIG:SOUR BUS");
    await touch(bb3, MENU_TRIGGER);
    await select(bb3, TRIGGER_SOURCE, triggerSource(1));
    await touch(bb3, STATUS_SET);
    assert.equal(await bb3.query("TRIG:SOUR?"), "IMM");
    assert.equal(await bb3.query("SYST:DIG:PIN1:FUNC?"), "NONE");
    assert.deepEqual(await bb3.errors(), []);
});

test("digital I/O: the functions of an input in a Dropdown", options, async bb3 => {
    await openFromMenu(bb3, MENU_IO);
    await select(bb3, DIN2_FUNCTION, din2Function(2));
    // the page keeps the change until it is set
    assert.equal(await bb3.query("SYST:DIG:PIN2:FUNC?"), "NONE");
    await touch(bb3, STATUS_SET);
    assert.equal(await bb3.query("SYST:DIG:PIN2:FUNC?"), "INH");

    await touch(bb3, MENU_IO);
    await select(bb3, DIN2_FUNCTION, din2Function(4));
    await touch(bb3, STATUS_SET);
    assert.equal(await bb3.query("SYST:DIG:PIN2:FUNC?"), "DLOG");
    assert.equal(await bb3.query("TRIG:DLOG:SOUR?"), "PIN2");
    assert.deepEqual(await bb3.errors(), []);
});

test("date and time: the format in a Dropdown", options, async bb3 => {
    await openSettings(bb3, SETTINGS_DATE_TIME);
    // DD-MM-YY 24H, MM-DD-YY 24H, DD-MM-YY 12H, MM-DD-YY 12H
    await select(bb3, DATE_TIME_FORMAT, dateTimeFormat(3));
    await touch(bb3, STATUS_SET);
    assert.equal(await configValue(bb3, "datetime", "format", "3"), "3");
    assert.deepEqual(await bb3.errors(), []);
});

test("user switch: the action in a popup, the user switch closes it", options, async bb3 => {
    await openMainMenu(bb3);
    // the action None: the user switch opens the popup, a second time closes it
    await touchWindow(bb3, USER_SWITCH_4);
    assert.equal(await bb3.queryInt("DEBU:PAGE?"), SELECT_PAGE);
    await touchWindow(bb3, USER_SWITCH_4);
    await waitForPage(bb3, page => page === PAGE.MAIN_MENU, "the main menu");

    // None, Encoder Step, Screenshot, ...
    await touchWindow(bb3, USER_SWITCH_4);
    await touch(bb3, userSwitchAction(1));
    await waitForPage(bb3, page => page === PAGE.MAIN_MENU, "the main menu");
    assert.equal(await configValue(bb3, "user_switch", "action", "1"), "1");
    assert.deepEqual(await bb3.errors(), []);
});
