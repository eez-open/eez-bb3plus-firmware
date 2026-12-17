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

// The Lock tile of the main menu locks the front panel with a tap, the Unlock
// tile in its place unlocks it with a tap. While the front panel is locked the
// other tiles do nothing: a tap shows "Front panel is locked!", also while the
// toast "Front panel is locked!" of the Lock tile is still up.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import {
    DISPLAY_X, DISPLAY_Y, MENU_LOCK, MENU_SETTINGS, PAGE,
    activePage, openMainMenu, touch, waitForNoToast, waitForPage, waitForToast
} from "../lib/gui.mjs";

// the Close button of the error toast
const TOAST_CLOSE = [400, 145];

const LOCKED = "Front panel is locked!";

// "Front panel is locked!" with its Close button, then the main menu again
async function expectLockedError(bb3) {
    assert.equal(await waitForToast(bb3, "the error"), LOCKED);
    await touch(bb3, TOAST_CLOSE);
    await waitForNoToast(bb3);
    assert.equal(await activePage(bb3), PAGE.MAIN_MENU);
}

test("a tap on Lock locks the front panel, a tap on Unlock unlocks it", { simOnly: true }, async bb3 => {
    await openMainMenu(bb3);
    assert.equal(await bb3.query("SYST:COMM:RLST?"), "LOC");

    // Lock, and Settings while its toast is up
    await bb3.write(`SIMU:TOUCH ${MENU_LOCK[0] + DISPLAY_X},${MENU_LOCK[1] + DISPLAY_Y}`);
    assert.equal(await waitForToast(bb3, "Lock"), LOCKED);
    assert.equal(await bb3.query("SYST:COMM:RLST?"), "REM");
    await touch(bb3, MENU_SETTINGS);
    // the error is shown after the toast of Lock
    await sleep(3000);
    await expectLockedError(bb3);

    // Settings without a toast
    await touch(bb3, MENU_SETTINGS);
    await expectLockedError(bb3);
    assert.equal(await bb3.query("SYST:COMM:RLST?"), "REM");

    // Unlock
    await touch(bb3, MENU_LOCK);
    assert.equal(await bb3.query("SYST:COMM:RLST?"), "LOC");
    await waitForNoToast(bb3);
    assert.equal(await activePage(bb3), PAGE.MAIN_MENU);

    // unlocked: the Settings tile works again
    await touch(bb3, MENU_SETTINGS);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS, "the settings");
    assert.deepEqual(await bb3.errors(), []);
});
