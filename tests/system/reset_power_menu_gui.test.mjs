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

// The Reset/Power tile of the main menu opens the Reset/Power menu (page
// reset_and_power_menu): Default (*RST), Display off, Standby, Restart, Reboot
// and Shutdown. Restart, Reboot and Shutdown ask first.

import assert from "node:assert/strict";

import { test } from "../lib/bb3test.mjs";
import { MENU_RESET_POWER, PAGE, openMainMenu, touch, waitForPage } from "../lib/gui.mjs";

// display coordinates: the tiles of the Reset/Power menu, 3 in a row
const RESET_POWER_REBOOT = [400, 348];

// the No button of the yes/no dialog
const YES_NO_NO = [428, 284];

test("Reboot of the Reset/Power menu asks first, No goes back to the main page", { simOnly: true }, async bb3 => {
    await openMainMenu(bb3);

    await touch(bb3, MENU_RESET_POWER);
    await waitForPage(bb3, page => page === PAGE.RESET_AND_POWER_MENU, "the Reset/Power menu");

    await touch(bb3, RESET_POWER_REBOOT);
    await waitForPage(bb3, page => page === PAGE.YES_NO, "the question of Reboot");

    await touch(bb3, YES_NO_NO);
    await waitForPage(bb3, page => page === PAGE.MAIN, "the main page");
    assert.deepEqual(await bb3.errors(), []);
});
