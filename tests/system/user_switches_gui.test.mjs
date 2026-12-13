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

// The user switches 1-3 show the main menu, the slot view configuration and
// the settings page of the first slot the main page shows (the page the slot
// button of the main menu opens). While the page of the switch is on the page
// stack, a click goes back one page, to the main page at the end. User switch
// 1 goes back the same way from the pages opened from the main menu (which
// closes then), from the first of them back to the main menu. Otherwise a
// click goes back to the main page at once and shows the page of the switch:
// the switches replace each other's pages. A page with unsaved changes asks
// first. User switch 3
// clicked again within 2 s, without a touch of the display or the encoder in
// between, shows the settings of the next slot shown, after the last one the
// main page. The page of a module has a negative id, which depends on the
// order the assets were first used, so the id of each slot's settings page is
// taken from the main menu first.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import {
    DISPLAY_X,
    DISPLAY_Y,
    MENU_FILES,
    MENU_MODULE_SETTINGS,
    MENU_SETTINGS,
    PAGE,
    USER_SWITCH_1,
    USER_SWITCH_2,
    USER_SWITCH_3,
    activePage,
    openMainMenu,
    touch,
    touchWindow,
    waitForGui,
    waitForPage,
} from "../lib/gui.mjs";

// display coordinates: the empty right part of the heading row of the Demo
// PSU settings page
const DEMO_PSU_SETTINGS_HEADING = [600, 20];
// the MQTT tile of the settings, the MQTT switch
const SETTINGS_MQTT = [693, 59];
const MQTT_SWITCH = [735, 71];
// the buttons of the question "All changes will be lost."
const QUESTION_NO = [448, 306];
const QUESTION_YES = [576, 306];
// the List program tile of the DCP405+ settings page
const DCP405PLUS_LIST_PROGRAM = [690, 80];

const isModulePage = page => page < 0;

// the main page shows the slots from this one (0 the first) in 3 columns
function scrollPosition(position) {
    return stateDir => {
        fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), `[slot_view]\n\tscrollPosition=${position}\n`);
    };
}

// The id of the settings page of the slot, opened from the main menu. The
// main page is shown again.
async function slotSettingsPage(bb3, slot) {
    await openMainMenu(bb3);
    await touch(bb3, MENU_MODULE_SETTINGS[slot]);
    const page = await waitForPage(bb3, isModulePage, `the settings of slot ${slot}`);
    await touchWindow(bb3, USER_SWITCH_3);
    await waitForPage(bb3, p => p === PAGE.MAIN, "the main page");
    return page;
}

async function press(bb3, userSwitch, page, what) {
    await touchWindow(bb3, userSwitch);
    await waitForPage(bb3, p => p === page, what);
}

// a click of the user switch without the wait of touchWindow: the next click
// comes well within 2 s
async function click(bb3, userSwitch, page, what) {
    await bb3.write(`SIMU:TOUCH ${userSwitch[0]},${userSwitch[1]}`);
    await waitForPage(bb3, p => p === page, what);
}

const TWO_MODULES = { 1: "demo-psu", 2: "mio168plus" };

test("user switch 3 opens the settings of the first slot, a later click closes them", { slots: TWO_MODULES, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    const slot1 = await slotSettingsPage(bb3, 1);

    await click(bb3, USER_SWITCH_3, slot1, "the settings of slot 1");
    await sleep(2500);
    await click(bb3, USER_SWITCH_3, PAGE.MAIN, "the main page");
    assert.deepEqual(await bb3.errors(), []);
});

test("user switch 3 clicked again within 2 s shows the next slot, after the last one the main page", { slots: TWO_MODULES, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    const slot1 = await slotSettingsPage(bb3, 1);
    const slot2 = await slotSettingsPage(bb3, 2);
    assert.notEqual(slot1, slot2);

    // slot 3 is shown, but empty
    await click(bb3, USER_SWITCH_3, slot1, "the settings of slot 1");
    await click(bb3, USER_SWITCH_3, slot2, "the settings of slot 2");
    await click(bb3, USER_SWITCH_3, PAGE.MAIN, "the main page");

    // again from the first slot
    await click(bb3, USER_SWITCH_3, slot1, "the settings of slot 1");
    await click(bb3, USER_SWITCH_3, slot2, "the settings of slot 2");
});

test("a touch of the display or the encoder between the clicks of user switch 3 closes the settings", { slots: TWO_MODULES, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    const slot1 = await slotSettingsPage(bb3, 1);

    await click(bb3, USER_SWITCH_3, slot1, "the settings of slot 1");
    const [x, y] = DEMO_PSU_SETTINGS_HEADING;
    await bb3.write(`SIMU:TOUCH ${x + DISPLAY_X},${y + DISPLAY_Y}`);
    await click(bb3, USER_SWITCH_3, PAGE.MAIN, "the main page");

    await click(bb3, USER_SWITCH_3, slot1, "the settings of slot 1");
    await bb3.write("DISP:ENC 1");
    await click(bb3, USER_SWITCH_3, PAGE.MAIN, "the main page");
});

test("user switches 1-3 replace each other's pages", { slots: TWO_MODULES, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    const slot1 = await slotSettingsPage(bb3, 1);

    await press(bb3, USER_SWITCH_1, PAGE.MAIN_MENU, "the main menu");
    await press(bb3, USER_SWITCH_3, slot1, "the settings of slot 1");
    await press(bb3, USER_SWITCH_2, PAGE.SLOT_VIEW_CONFIGURATION, "the slot view configuration");
    await press(bb3, USER_SWITCH_3, slot1, "the settings of slot 1");
    await press(bb3, USER_SWITCH_1, PAGE.MAIN_MENU, "the main menu");
    await press(bb3, USER_SWITCH_1, PAGE.MAIN, "the main page");

    // the settings page the main menu opened is the only page on the stack
    await openMainMenu(bb3);
    await touch(bb3, MENU_MODULE_SETTINGS[1]);
    await waitForPage(bb3, p => p === slot1, "the settings of slot 1");
    await press(bb3, USER_SWITCH_2, PAGE.SLOT_VIEW_CONFIGURATION, "the slot view configuration");
    await press(bb3, USER_SWITCH_2, PAGE.MAIN, "the main page");
});

// the MQTT settings, the System Settings page under them
async function openMqttSettings(bb3) {
    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await touch(bb3, SETTINGS_MQTT);
    await waitForPage(bb3, p => p === PAGE.SYS_SETTINGS_MQTT, "the MQTT settings");
}

test("user switch 1 goes back one page per click through the pages opened from the main menu", { simOnly: true }, async bb3 => {
    await openMqttSettings(bb3);
    await press(bb3, USER_SWITCH_1, PAGE.SYS_SETTINGS, "the settings");
    await press(bb3, USER_SWITCH_1, PAGE.MAIN_MENU, "the main menu");
    await press(bb3, USER_SWITCH_1, PAGE.MAIN, "the main page");

    // a page shown in place of the stack (the file manager)
    await openMainMenu(bb3);
    await touch(bb3, MENU_FILES);
    await waitForPage(bb3, p => p === PAGE.FILE_MANAGER, "the file manager");
    await press(bb3, USER_SWITCH_1, PAGE.MAIN_MENU, "the main menu");
    await press(bb3, USER_SWITCH_1, PAGE.MAIN, "the main page");
    assert.deepEqual(await bb3.errors(), []);
});

test("a user switch whose page is not on the stack shows its page at once", { simOnly: true }, async bb3 => {
    await openMqttSettings(bb3);
    await press(bb3, USER_SWITCH_2, PAGE.SLOT_VIEW_CONFIGURATION, "the slot view configuration");
    // the main page under it
    await press(bb3, USER_SWITCH_2, PAGE.MAIN, "the main page");
    assert.deepEqual(await bb3.errors(), []);
});

test("a user switch goes back over the pages above its page, then the main page stays", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    // the List program tile is shown in the list mode
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:MODE LIST");
    await bb3.write("CURR:MODE LIST");

    async function openListEditor() {
        await openMainMenu(bb3);
        await touch(bb3, MENU_MODULE_SETTINGS[1]);
        const page = await waitForPage(bb3, isModulePage, "the settings of slot 1");
        await touch(bb3, DCP405PLUS_LIST_PROGRAM);
        await waitForPage(bb3, p => p === PAGE.EDIT_LIST, "the list editor");
        return page;
    }

    const slot1 = await openListEditor();
    await press(bb3, USER_SWITCH_3, slot1, "the settings of slot 1");
    await press(bb3, USER_SWITCH_3, PAGE.MAIN, "the main page");

    // the pages were opened from the main menu: user switch 1 goes back to it
    await openListEditor();
    await press(bb3, USER_SWITCH_1, slot1, "the settings of slot 1");
    await press(bb3, USER_SWITCH_1, PAGE.MAIN_MENU, "the main menu");
    await press(bb3, USER_SWITCH_1, PAGE.MAIN, "the main page");

    // another switch: its page at once
    await openListEditor();
    await press(bb3, USER_SWITCH_2, PAGE.SLOT_VIEW_CONFIGURATION, "the slot view configuration");
    assert.deepEqual(await bb3.errors(), []);
});

test("a user switch on a page with unsaved changes asks first", { simOnly: true }, async bb3 => {
    // to the page of the switch at once: Yes goes on to it
    await openMqttSettings(bb3);
    await touch(bb3, MQTT_SWITCH);
    await press(bb3, USER_SWITCH_2, PAGE.ARE_YOU_SURE_WITH_MESSAGE, "the question");
    await touch(bb3, QUESTION_NO);
    await waitForPage(bb3, p => p === PAGE.SYS_SETTINGS_MQTT, "the MQTT settings");
    await press(bb3, USER_SWITCH_2, PAGE.ARE_YOU_SURE_WITH_MESSAGE, "the question");
    await touch(bb3, QUESTION_YES);
    await waitForPage(bb3, p => p === PAGE.SLOT_VIEW_CONFIGURATION, "the slot view configuration");

    // one page back: Yes closes only that page
    await openMqttSettings(bb3);
    await touch(bb3, MQTT_SWITCH);
    await press(bb3, USER_SWITCH_1, PAGE.ARE_YOU_SURE_WITH_MESSAGE, "the question");
    await touch(bb3, QUESTION_YES);
    await waitForPage(bb3, p => p === PAGE.SYS_SETTINGS, "the settings");

    // the changes are discarded: MQTT is still off, no question
    await touch(bb3, SETTINGS_MQTT);
    await waitForPage(bb3, p => p === PAGE.SYS_SETTINGS_MQTT, "the MQTT settings");
    await press(bb3, USER_SWITCH_1, PAGE.SYS_SETTINGS, "the settings");
    assert.deepEqual(await bb3.errors(), []);
});

test("user switch 3 follows the scroll position of the main page", {
    slots: TWO_MODULES,
    simOnly: true,
    beforeStart: scrollPosition(1),
}, async bb3 => {
    await waitForGui(bb3);
    const slot2 = await slotSettingsPage(bb3, 2);

    await press(bb3, USER_SWITCH_3, slot2, "the settings of slot 2");
});

test("user switch 3 skips an empty slot", { slots: { 2: "demo-psu" }, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    const slot2 = await slotSettingsPage(bb3, 2);

    await press(bb3, USER_SWITCH_3, slot2, "the settings of slot 2");
});

test("user switch 3 does nothing when the slots shown are empty", { slots: { 5: "demo-psu" }, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    assert.equal(await activePage(bb3), PAGE.MAIN);

    await touchWindow(bb3, USER_SWITCH_3);
    assert.equal(await activePage(bb3), PAGE.MAIN);
});
