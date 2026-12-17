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

// The main menu (page main_menu of src/bb3-plus-firmware.eez-project), driven
// by touches (SIMUlator:TOUCH): the tiles of its middle row open the system
// settings pages they name, Back of those pages goes back to the main menu,
// Home of the main menu to the main page; Slot view opens the slot view
// configuration (a popup) over the main page. The tiles of the System Settings
// page: Encoder and User switches.

import assert from "node:assert/strict";

import { test } from "../lib/bb3test.mjs";
import {
    MENU_IO,
    MENU_RAMP_AND_DELAY,
    MENU_SETTINGS,
    MENU_SLOT_VIEW,
    MENU_TRACKING,
    MENU_TRIGGER,
    PAGE,
    USER_SWITCH_2,
    openMainMenu,
    touch,
    touchWindow,
    waitForPage,
} from "../lib/gui.mjs";

const options = { slots: { 1: "dcp405plus", 2: "dcp405plus" }, simOnly: true };

// the icon at the left of the bar at the bottom: Back of a page, Home of the
// main menu
const BAR_ICON = [34, 452];

test("the tiles of the middle row of the main menu open their settings pages, Back goes back to the main menu", options, async bb3 => {
    await openMainMenu(bb3);
    for (const [tile, page, what] of [
        [MENU_TRIGGER, PAGE.SYS_SETTINGS_TRIGGER, "the trigger settings"],
        [MENU_RAMP_AND_DELAY, PAGE.SYS_SETTINGS_RAMP_AND_DELAY, "the ramp and delay settings"],
        [MENU_TRACKING, PAGE.SYS_SETTINGS_TRACKING, "the tracking and coupling settings"],
        [MENU_IO, PAGE.SYS_SETTINGS_IO, "the digital I/O settings"],
    ]) {
        await touch(bb3, tile);
        await waitForPage(bb3, p => p === page, what);
        await touch(bb3, BAR_ICON);
        await waitForPage(bb3, p => p === PAGE.MAIN_MENU, `the main menu, back from ${what}`);
    }

    await touch(bb3, MENU_SETTINGS);
    await waitForPage(bb3, p => p === PAGE.SYS_SETTINGS, "the system settings");
    await touch(bb3, BAR_ICON);
    await waitForPage(bb3, p => p === PAGE.MAIN_MENU, "the main menu, back from the system settings");

    await touch(bb3, BAR_ICON);
    await waitForPage(bb3, p => p === PAGE.MAIN, "the main page, by Home of the main menu");
    assert.deepEqual(await bb3.errors(), []);
});

// the tiles of the System Settings page
const SETTINGS_ENCODER = [302, 263];
const SETTINGS_USER_SWITCHES = [498, 263];
const SETTINGS_SYSTEM_INFO = [694, 365];

test("the Encoder, User switches and System info tiles of the System Settings open their pages", options, async bb3 => {
    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await waitForPage(bb3, p => p === PAGE.SYS_SETTINGS, "the system settings");
    for (const [tile, page, what] of [
        [SETTINGS_ENCODER, PAGE.SYS_SETTINGS_ENCODER, "the encoder settings"],
        [SETTINGS_USER_SWITCHES, PAGE.SYS_SETTINGS_USER_SWITCHES, "the user switch settings"],
        [SETTINGS_SYSTEM_INFO, PAGE.SYS_INFO, "the system information"],
    ]) {
        await touch(bb3, tile);
        await waitForPage(bb3, p => p === page, what);
        await touch(bb3, BAR_ICON);
        await waitForPage(bb3, p => p === PAGE.SYS_SETTINGS, `the system settings, back from ${what}`);
    }
    assert.deepEqual(await bb3.errors(), []);
});

test("Slot view of the main menu opens the slot view configuration over the main page", options, async bb3 => {
    await openMainMenu(bb3);
    await touch(bb3, MENU_SLOT_VIEW);
    await waitForPage(bb3, p => p === PAGE.SLOT_VIEW_CONFIGURATION, "the slot view configuration");
    // user switch 2 shows the same place: its click goes back to the main page
    await touchWindow(bb3, USER_SWITCH_2);
    await waitForPage(bb3, p => p === PAGE.MAIN, "the main page under the popup");
    assert.deepEqual(await bb3.errors(), []);
});
