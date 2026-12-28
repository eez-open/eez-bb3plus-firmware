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

// Touches on the simulator (SIMUlator:TOUCH) for the tests of the GUI. The
// simulator window has the front panel, the display is at DISPLAY_X,
// DISPLAY_Y in it. A touch lands in the next frames, so every touch waits.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { REPO_ROOT } from "./bb3test.mjs";

export const DISPLAY_X = 203;
export const DISPLAY_Y = 124;

// front panel buttons left of the display, window coordinates: the user
// switches with their default actions, 1 the main menu, 2 the slot view
// configuration, 3 the module settings (of the first slot of the main page),
// 4 the encoder step
export const USER_SWITCH_1 = [106, 165];
export const USER_SWITCH_2 = [106, 299];
export const USER_SWITCH_3 = [106, 432];
export const USER_SWITCH_4 = [106, 565];

// the tiles of the main menu (display coordinates)
export const MENU_START_RECORDING = [88, 76]; // also triggers the one that waits; Stop recording while one runs
export const MENU_RECORDINGS = [244, 76];
export const MENU_FILES = [400, 76];
export const MENU_SCRIPTS = [556, 76];
export const MENU_FUNCTION_GENERATOR = [88, 212];
export const MENU_RAMP_AND_DELAY = [244, 212];
export const MENU_TRIGGER = [400, 212];
export const MENU_TRACKING = [556, 212];
export const MENU_IO = [712, 212];
export const MENU_SLOT_VIEW = [244, 348];
export const MENU_SETTINGS = [400, 348];
export const MENU_LOCK = [556, 348]; // Lock, or Unlock while the front panel is locked
export const MENU_RESET_POWER = [712, 348];

// the tile History of the page Settings and the button of its page
export const SETTINGS_HISTORY = [106, 365];
export const VIEW_HISTORY = [708, 452];

// the Scripts page: script i of the list (sorted by name) and the Stop button
// of the running script
export const scriptsItem = i => [300, 52 + 80 * i];
export const scriptsStop = i => [728, 52 + 80 * i];

// the numeric keypad
export const KEYPAD = {
    0: [259, 352], 1: [259, 288], 2: [352, 288], 3: [446, 288], 4: [259, 224],
    5: [352, 224], 6: [446, 224], 7: [259, 160], 8: [352, 160], 9: [446, 160],
    ".": [352, 352]
};
export const KEYPAD_OK = [493, 424];
export const KEYPAD_CANCEL = [305, 424];

// the numeric keypad with ranges: range i of more than five (two columns), the
// keys are 144 px more to the right
export const keypadRange = i => [134 + 132 * Math.floor(i / 5), [160, 224, 288, 352, 424][i % 5]];
export const inKeypadWithRanges = ([x, y]) => [x + 144, y];

// The menu of the sections (Overview, Digital inputs, ...) in the views of slot
// 1 of the MIO168+ and the BIO2210, by the layout of the main page: points that
// open it, the x of its items.
export const SECTION_MENU = {
    0: { menu: [[24, 55], [100, 55], [100, 82], [232, 66]], itemX: 150 },
    2: { menu: [[26, 65], [26, 101]], itemX: 130 },
    4: { menu: [[400, 73], [488, 73]], itemX: 400 }
};

export async function openSectionMenu(bb3, point) {
    await touch(bb3, point);
    await waitForPage(bb3, page => page === INTERNAL_PAGE.SELECT_FROM_ENUM, `the menu of the sections, from ${point}`);
}

export async function selectSection(bb3, layout, section, point = SECTION_MENU[layout].menu[0]) {
    await openSectionMenu(bb3, point);
    // the menu ends 30 px above the bottom of the display, its padding is 8 px
    // and its 7 items are 56 px high
    await touch(bb3, [SECTION_MENU[layout].itemX, 480 - 30 - 8 - (7 - section) * 56 + 28]);
    await waitForPage(bb3, page => page === PAGE.MAIN, "the main page");
}

// The front panel (window coordinates).
export async function touchWindow(bb3, [x, y]) {
    await bb3.write(`SIMU:TOUCH ${x},${y}`);
    await sleep(1000);
}

// The display (display coordinates).
export async function touch(bb3, [x, y]) {
    await touchWindow(bb3, [x + DISPLAY_X, y + DISPLAY_Y]);
}

// A finger put on the display, moved to another point in durationMs and lifted
// there (display coordinates). A swipe: 300 px in 300 ms is a flick.
export async function drag(bb3, [x1, y1], [x2, y2], durationMs = 300) {
    await bb3.write(`SIMU:TOUCH ${x1 + DISPLAY_X},${y1 + DISPLAY_Y},${x2 + DISPLAY_X},${y2 + DISPLAY_Y},${durationMs}`);
    await sleep(durationMs + 1000);
}

// Two fingers put on the display at the points of from, moved to the points of to in durationMs and lifted there
// together (display coordinates). Returns the least and the most it can zoom a chart, how much farther the fingers
// are from each other: it starts after a few pixels, and the frames can be late.
export async function pinch(bb3, from, to, durationMs = 1000) {
    const inWindow = ([x, y]) => `${x + DISPLAY_X},${y + DISPLAY_Y}`;
    await bb3.write(`SIMU:TOUCH ${inWindow(from[0])},${inWindow(to[0])},${durationMs},${inWindow(from[1])},${inWindow(to[1])}`);
    await sleep(durationMs + 1000);
    const distance = ([[x1, y1], [x2, y2]]) => Math.hypot(x2 - x1, y2 - y1);
    const start = distance(from);
    const end = distance(to);
    const step = (end - start) * 0.25;
    // 8 px and the part of a frame that comes after them
    const startAfter = start + Math.sign(end - start) * (8 + Math.abs(step));
    const scales = [(end - step) / startAfter, end / (start + Math.sign(end - start) * 8)];
    return { least: Math.min(...scales), most: Math.max(...scales) };
}

// Types the number on the open numeric keypad and takes it. The place of the keys:
// inKeypadWithRanges for the keypad with ranges.
export async function enterOnKeypad(bb3, text, place = point => point) {
    for (const ch of text) {
        await touch(bb3, place(KEYPAD[ch]));
    }
    await touch(bb3, place(KEYPAD_OK));
}

// The ids of the BB3+ pages by name, e.g. PAGE.MAIN_MENU: PAGE_ID_MAIN_MENU of
// src/bb3/gui/document.h, what DEBUg:PAGE? answers.
export const PAGE = Object.fromEntries(
    [...fs.readFileSync(path.join(REPO_ROOT, "src", "bb3", "gui", "document.h"), "utf8").matchAll(/\bPAGE_ID_(\w+) = (\d+)/g)]
        .map(([, name, id]) => [name, parseInt(id)])
);

// The history of the main menu: View History of the page Settings > History. The page is left open there, so
// Back goes to the settings.
export async function openHistory(bb3) {
    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS, "the settings");
    await touch(bb3, SETTINGS_HISTORY);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_HISTORY, "the history settings");
    await touch(bb3, VIEW_HISTORY);
    await waitForPage(bb3, page => page === PAGE.HISTORY, "the history");
}

// The ids of the pages of the framework (eez/gui/gui.h).
export const INTERNAL_PAGE = { SELECT_FROM_ENUM: 32001 };

// The id of the active page of the GUI (as of the last frame).
export async function activePage(bb3) {
    return await bb3.queryInt("DEBU:PAGE?");
}

// Waits until the active page is one for which condition(page id) is true.
// Returns the page id.
export async function waitForPage(bb3, condition, what, timeoutMs = 30000) {
    for (const end = Date.now() + timeoutMs; ; ) {
        const page = await activePage(bb3);
        if (condition(page)) {
            return page;
        }
        assert.ok(Date.now() < end, `${what}: the active page is still ${page}`);
        await sleep(50);
    }
}

// The message (toast) above the pages, "" if none is shown (as of the last
// frame). It is not a page: the active page is the one below it.
export async function toastMessage(bb3) {
    return await bb3.queryStr("DEBU:TOAS?");
}

// Waits until a toast is shown. Returns its message.
export async function waitForToast(bb3, what, timeoutMs = 30000) {
    for (const end = Date.now() + timeoutMs; ; ) {
        const message = await toastMessage(bb3);
        if (message) {
            return message;
        }
        assert.ok(Date.now() < end, `no toast: ${what}`);
        await sleep(50);
    }
}

// Waits until no toast is shown (e.g. after its Close button was touched).
export async function waitForNoToast(bb3, timeoutMs = 30000) {
    for (const end = Date.now() + timeoutMs; ; ) {
        const message = await toastMessage(bb3);
        if (!message) {
            return;
        }
        assert.ok(Date.now() < end, `the toast "${message}" is still shown`);
        await sleep(50);
    }
}

// Waits until the GUI has started: BB3+ shows the welcome page first, longer
// while the PC is busy, and a touch or a user switch there only closes it.
export async function waitForGui(bb3) {
    await waitForPage(bb3, page => page !== 0 && page !== PAGE.WELCOME, "the welcome page");
}

// The main menu, after the start of the GUI. User switch 1 shows the pages
// opened from the main menu before, if they were left open; then each click
// goes back one page.
export async function openMainMenu(bb3) {
    await waitForGui(bb3);
    for (let clicks = 0; (await activePage(bb3)) !== PAGE.MAIN_MENU; clicks++) {
        assert.ok(clicks < 10, "the main menu doesn't open");
        await touchWindow(bb3, USER_SWITCH_1);
    }
}

// beforeStart of a test of the main page with the notifications bar and all the
// slots, also the empty ones and those that don't work (by default they are
// hidden). lines: more properties of [slot_view], e.g. "layout=2".
export const showAllOnMainPage = (...lines) => stateDir => {
    fs.appendFileSync(
        path.join(stateDir, "storage", "config.txt"),
        ["[slot_view]", "hideErrorSlots=0", "hideNotificationsBar=0", ...lines].join("\n\t") + "\n"
    );
};

// The page of a module has a negative id, which depends on the order the
// assets were first used.
export const isModulePage = page => page < 0;

// Opens the settings page of the slot with a swipe from the slot on the main
// page: up in the layouts of columns, left in the layouts of rows, from the
// point `from`; or up from the point `title`, the title of the slot in a layout
// of columns. By default from the title of the slot in the layout of 3 columns.
// Returns the page id.
const SLOT_TITLE_IN_3_COLUMNS = { 1: [133, 26], 2: [400, 26], 3: [667, 26] };
export async function openSlotSettings(bb3, slot, { from, left = false, title = SLOT_TITLE_IN_3_COLUMNS[slot] } = {}) {
    await waitForGui(bb3);
    await waitForPage(bb3, p => p === PAGE.MAIN, "the main page");
    if (!from) {
        const [x, y] = title;
        await drag(bb3, [x, y], [x, y - 300]);
    } else {
        const [x, y] = from;
        await drag(bb3, from, left ? [x - 300, y] : [x, y - 300]);
    }
    return await waitForPage(bb3, isModulePage, `the settings of slot ${slot}`);
}

// The id of the settings page of the slot (openSlotSettings). The main page is
// shown again.
export async function slotSettingsPage(bb3, slot, options) {
    const page = await openSlotSettings(bb3, slot, options);
    await touchWindow(bb3, USER_SWITCH_3);
    await waitForPage(bb3, p => p === PAGE.MAIN, "the main page");
    return page;
}
