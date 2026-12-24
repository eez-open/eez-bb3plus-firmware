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

// The swipes of the main page. Where the slots are side by side (3 columns,
// 2 columns, max) a swipe down opens the main menu and a swipe up the
// settings of the slot under the finger. Where the slots are one below the
// other (3 rows, 2 rows) a swipe right opens the main menu and a swipe left
// the settings of the slot. The opposite swipe goes back to the main page:
// on the main menu the swipe that opens the settings, on the settings the
// swipe that opens the main menu. The pages follow the finger: lifted with a
// flick, or without one past half of the way, the swipe is finished,
// otherwise the page comes back. A list under the finger that can still
// scroll the way the finger moves scrolls instead. The widget under the finger
// is not drawn pressed when the finger starts a swipe.
//
// The swipe back goes to the main page also from the pages opened from the
// main menu and from the settings of a slot. They stay open, also with their
// unsaved changes: the next swipe to that side (or user switch 1 and 3, the
// Settings icon of the slot) shows them again. The settings side keeps the
// pages of each slot.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import {
    DISPLAY_X,
    DISPLAY_Y,
    MENU_FILES,
    MENU_FUNCTION_GENERATOR,
    MENU_SETTINGS,
    PAGE,
    USER_SWITCH_1,
    USER_SWITCH_3,
    activePage,
    drag,
    isModulePage,
    openMainMenu,
    showAllOnMainPage,
    slotSettingsPage,
    touch,
    touchWindow,
    waitForGui,
    waitForNoToast,
    waitForPage,
    waitForToast,
} from "../lib/gui.mjs";
import { PushClient, stableDisplayImage } from "../lib/push.mjs";
import { ScpiError } from "../lib/scpi.mjs";

const LAYOUT_3_COLUMNS = 0;
const LAYOUT_2_COLUMNS = 1;
const LAYOUT_3_ROWS = 2;
const LAYOUT_2_ROWS = 3;
const LAYOUT_MAX = 4;

// the layout of the main page, which shows the slots from scrollPosition (0
// the first)
function slotView(layout, scrollPosition = 0) {
    return stateDir => {
        fs.appendFileSync(
            path.join(stateDir, "storage", "config.txt"),
            `[slot_view]\n\tlayout=${layout}\n\tscrollPosition=${scrollPosition}\n`
        );
    };
}

// slot views without a list in them
const TWO_MODULES = { 1: "dcp405plus", 2: "demo-psu" };

// a flick of 300 px from the point (display coordinates)
const swipeDown = (bb3, [x, y]) => drag(bb3, [x, y], [x, y + 300]);
const swipeUp = (bb3, [x, y]) => drag(bb3, [x, y], [x, y - 300]);
const swipeRight = (bb3, [x, y]) => drag(bb3, [x, y], [x + 300, y]);
const swipeLeft = (bb3, [x, y]) => drag(bb3, [x, y], [x - 300, y]);

async function expectPage(bb3, page, what) {
    assert.equal(await activePage(bb3), page, what);
}

async function backToMainPage(bb3, userSwitch) {
    await touchWindow(bb3, userSwitch);
    await waitForPage(bb3, page => page === PAGE.MAIN, "the main page");
}

// The id of the settings page of the only module, by user switch 3 (a swipe
// from the slot would move the pager of the MIO168+). The main page is shown
// again.
async function onlyModuleSettingsPage(bb3) {
    await touchWindow(bb3, USER_SWITCH_3);
    const page = await waitForPage(bb3, isModulePage, "the settings of the module");
    await backToMainPage(bb3, USER_SWITCH_3);
    return page;
}

// where the finger starts on the main menu and on the settings pages
const CENTER = [400, 240];
// where a swipe up starts on the pages opened from the main menu: the bar at
// the bottom, out of the content that scrolls up
const BOTTOM = [400, 455];

// the MQTT tile of the settings, the MQTT switch
const SETTINGS_MQTT = [693, 59];
const MQTT_SWITCH = [735, 71];
// the buttons of the question "All changes will be lost."
const QUESTION_YES = [576, 306];

// the MQTT settings, opened from the main menu, over the settings
async function openMqttSettings(bb3) {
    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await touch(bb3, SETTINGS_MQTT);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_MQTT, "the MQTT settings");
}

// slots: where the finger starts on each slot view, by slot
async function checkSwipes(bb3, { toMenu, toSettings, across, slots }) {
    await waitForGui(bb3);
    const settingsPages = {};
    for (const [slot, from] of Object.entries(slots)) {
        settingsPages[slot] = await slotSettingsPage(bb3, slot, { from, left: toSettings === swipeLeft });
    }

    for (const [slot, point] of Object.entries(slots)) {
        await toMenu(bb3, point);
        await expectPage(bb3, PAGE.MAIN_MENU, `the main menu, from slot ${slot}`);
        // only the opposite swipe goes back
        for (const swipe of [toMenu, ...across]) {
            await swipe(bb3, CENTER);
            await expectPage(bb3, PAGE.MAIN_MENU, "another swipe on the main menu");
        }
        await toSettings(bb3, CENTER);
        await expectPage(bb3, PAGE.MAIN, "back from the main menu");

        await toSettings(bb3, point);
        await expectPage(bb3, settingsPages[slot], `the settings of slot ${slot}`);
        for (const swipe of across) {
            await swipe(bb3, CENTER);
            await expectPage(bb3, settingsPages[slot], `a swipe across on the settings of slot ${slot}`);
        }
        await toMenu(bb3, CENTER);
        await expectPage(bb3, PAGE.MAIN, `back from the settings of slot ${slot}`);
    }

    // along the slots the main page stays (its slots scroll)
    const point = Object.values(slots)[0];
    for (const swipe of across) {
        await swipe(bb3, point);
        await expectPage(bb3, PAGE.MAIN, "a swipe along the slots");
    }

    assert.deepEqual(await bb3.errors(), []);
}

const COLUMNS = { toMenu: swipeDown, toSettings: swipeUp, across: [swipeLeft, swipeRight] };
const ROWS = { toMenu: swipeRight, toSettings: swipeLeft, across: [swipeUp, swipeDown] };

test("3 columns: a swipe down opens the main menu, a swipe up the settings of the slot under the finger, the opposite swipe goes back", {
    slots: TWO_MODULES,
    simOnly: true,
    beforeStart: slotView(LAYOUT_3_COLUMNS),
}, async bb3 => {
    await checkSwipes(bb3, { ...COLUMNS, slots: { 1: [130, 250], 2: [400, 250] } });
});

test("2 columns: a swipe down opens the main menu, a swipe up the settings of the slot under the finger, the opposite swipe goes back", {
    slots: TWO_MODULES,
    simOnly: true,
    beforeStart: slotView(LAYOUT_2_COLUMNS),
}, async bb3 => {
    await checkSwipes(bb3, { ...COLUMNS, slots: { 1: [200, 250], 2: [600, 250] } });
});

test("max: a swipe down opens the main menu, a swipe up the settings of the slot shown, the opposite swipe goes back", {
    slots: TWO_MODULES,
    simOnly: true,
    beforeStart: slotView(LAYOUT_MAX, 1),
}, async bb3 => {
    await checkSwipes(bb3, { ...COLUMNS, slots: { 2: [400, 250] } });
});

test("3 rows: a swipe right opens the main menu, a swipe left the settings of the slot under the finger, the opposite swipe goes back", {
    slots: TWO_MODULES,
    simOnly: true,
    beforeStart: slotView(LAYOUT_3_ROWS),
}, async bb3 => {
    await checkSwipes(bb3, { ...ROWS, slots: { 1: [400, 110], 2: [400, 260] } });
});

test("2 rows: a swipe right opens the main menu, a swipe left the settings of the slot under the finger, the opposite swipe goes back", {
    slots: TWO_MODULES,
    simOnly: true,
    beforeStart: slotView(LAYOUT_2_ROWS),
}, async bb3 => {
    await checkSwipes(bb3, { ...ROWS, slots: { 1: [400, 150], 2: [400, 370] } });
});

// the finger moves in durationMs, without the wait of drag: the page is asked
// while the finger is still down
async function startDrag(bb3, [x1, y1], [x2, y2], durationMs) {
    await bb3.write(`SIMU:TOUCH ${x1 + DISPLAY_X},${y1 + DISPLAY_Y},${x2 + DISPLAY_X},${y2 + DISPLAY_Y},${durationMs}`);
}

test("a finger lifted without a flick before half of the way: the main page comes back", {
    slots: TWO_MODULES,
    simOnly: true,
}, async bb3 => {
    await waitForGui(bb3);

    // 80 px in 2 s
    await startDrag(bb3, [130, 100], [130, 180], 2000);
    await sleep(1200);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu comes in with the finger");
    await sleep(1800);
    await expectPage(bb3, PAGE.MAIN, "the main page is back");

    await startDrag(bb3, [130, 400], [130, 320], 2000);
    await sleep(1200);
    assert.ok((await activePage(bb3)) < 0, "the settings of slot 1 come in with the finger");
    await sleep(1800);
    await expectPage(bb3, PAGE.MAIN, "the main page is back");

    // the main page works as before
    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu");
    await touch(bb3, MENU_SETTINGS);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS, "the settings, from the main menu");
    assert.deepEqual(await bb3.errors(), []);
});

test("a finger lifted without a flick past half of the way: the swipe is finished", {
    slots: TWO_MODULES,
    simOnly: true,
}, async bb3 => {
    await waitForGui(bb3);

    // 300 px in 3 s
    await drag(bb3, [130, 100], [130, 400], 3000);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu");
    assert.deepEqual(await bb3.errors(), []);
});

test("no swipe to the settings of an empty slot", { slots: TWO_MODULES, simOnly: true, beforeStart: showAllOnMainPage() }, async bb3 => {
    await waitForGui(bb3);

    // slot 3
    await startDrag(bb3, [660, 400], [660, 100], 1500);
    await sleep(800);
    await expectPage(bb3, PAGE.MAIN, "the finger moves up on the empty slot");
    await sleep(1700);
    await expectPage(bb3, PAGE.MAIN, "after the swipe up on the empty slot");

    // the main menu is opened from there too
    await swipeDown(bb3, [660, 100]);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu");
    assert.deepEqual(await bb3.errors(), []);
});

test("a swipe from outside of the slots opens the settings of the first slot with a module", {
    slots: { 2: "demo-psu" },
    simOnly: true,
    beforeStart: showAllOnMainPage(`layout=${LAYOUT_3_ROWS}`),
}, async bb3 => {
    await waitForGui(bb3);
    const slot2 = await slotSettingsPage(bb3, 2, { from: [400, 260], left: true });

    // on the row of the empty slot 1
    await swipeLeft(bb3, [500, 110]);
    await expectPage(bb3, PAGE.MAIN, "a swipe left on the empty slot");

    // on the notifications bar
    await swipeLeft(bb3, [500, 20]);
    await expectPage(bb3, slot2, "the settings of slot 2");
    assert.deepEqual(await bb3.errors(), []);
});

// No module to show: nothing is installed, or the slots of the modules are
// hidden (Show only working slots). A module without a simulator library has no
// firmware.
const onlyWorkingSlots = (layout, hideNotificationsBar = 0) => stateDir => {
    fs.appendFileSync(
        path.join(stateDir, "storage", "config.txt"),
        `[slot_view]\n\tlayout=${layout}\n\thideErrorSlots=1\n\thideNotificationsBar=${hideNotificationsBar}\n`
    );
};

for (const [name, layout, swipe, swipeBack] of [
    ["2 columns", LAYOUT_2_COLUMNS, swipeUp, swipeDown],
    ["2 rows", LAYOUT_2_ROWS, swipeLeft, swipeRight],
]) {
    test(`no module installed, ${name}: the swipe to the settings shows a page with a message, the opposite swipe goes back`, {
        slots: {},
        simOnly: true,
        beforeStart: onlyWorkingSlots(layout),
    }, async bb3 => {
        await waitForGui(bb3);
        await swipe(bb3, [400, 380]);
        await expectPage(bb3, PAGE.NO_MODULE_SETTINGS, "the page without a module");
        await swipeBack(bb3, [400, 100]);
        await expectPage(bb3, PAGE.MAIN, "the main page");
        await swipeBack(bb3, [400, 100]);
        await expectPage(bb3, PAGE.MAIN_MENU, "the main menu");
        assert.deepEqual(await bb3.errors(), []);
    });
}

test("the only module is hidden because it doesn't work: the swipe to the settings shows a page with a message", {
    slots: {},
    simOnly: true,
    beforeStart: stateDir => {
        onlyWorkingSlots(LAYOUT_2_COLUMNS)(stateDir);
        fs.writeFileSync(path.join(stateDir, "storage", "slot_types.txt"), "slot1=0x0001\n");
    },
}, async bb3 => {
    await waitForGui(bb3);
    await swipeUp(bb3, [400, 380]);
    await expectPage(bb3, PAGE.NO_MODULE_SETTINGS, "the page without a module");
    await swipeDown(bb3, [400, 100]);
    await expectPage(bb3, PAGE.MAIN, "the main page");
    assert.deepEqual(await bb3.errors(), []);
});

// the Close button of the error toast
const TOAST_CLOSE = [400, 145];
const LOCKED = "Front panel is locked!";

test("no swipe while the front panel is locked", { slots: TWO_MODULES, simOnly: true }, async bb3 => {
    await waitForGui(bb3);

    // the touch shows "Front panel is locked!" as any other touch
    await bb3.write("SYST:COMM:RLST REM");
    for (const [from, to] of [[[130, 100], [130, 400]], [[130, 400], [130, 100]]]) {
        await startDrag(bb3, from, to, 1500);
        await sleep(800);
        await expectPage(bb3, PAGE.MAIN, "the finger moves");
        assert.equal(await waitForToast(bb3, "a touch while locked"), LOCKED);
        await sleep(1700);
        await expectPage(bb3, PAGE.MAIN, "the finger is lifted");
        await touch(bb3, TOAST_CLOSE);
        await waitForNoToast(bb3);
    }

    await bb3.write("SYST:COMM:RLST LOC");
    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu, unlocked");

    // and no swipe back; the finger starts on the Settings tile (the Unlock
    // tile works while the front panel is locked: no message)
    await bb3.write("SYST:COMM:RLST REM");
    await startDrag(bb3, [400, 400], [400, 100], 1500);
    await sleep(800);
    await expectPage(bb3, PAGE.MAIN_MENU, "the finger moves on the main menu");
    assert.equal(await waitForToast(bb3, "a touch while locked, on the main menu"), LOCKED);
    await sleep(1700);
    await touch(bb3, TOAST_CLOSE);
    await waitForNoToast(bb3);

    await bb3.write("SYST:COMM:RLST LOC");
    await swipeUp(bb3, CENTER);
    await expectPage(bb3, PAGE.MAIN, "back from the main menu, unlocked");
    assert.deepEqual(await bb3.errors(), []);
});

test("the pager of the MIO168+ view takes the swipes it can scroll with", {
    slots: { 1: "mio168plus" },
    simOnly: true,
    beforeStart: slotView(LAYOUT_2_ROWS),
}, async bb3 => {
    await waitForGui(bb3);
    const slot1 = await onlyModuleSettingsPage(bb3);

    // the pages of the pager are side by side, the finger is on it
    const PAGER = [500, 150];
    // the left part of the row, with the slot number, is outside of the pager
    const SLOT_NUMBER = [40, 150];

    // the pager is at its first page: nothing to scroll to with a swipe right
    await swipeRight(bb3, PAGER);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu, the pager at its first page");
    await backToMainPage(bb3, USER_SWITCH_1);

    // a swipe left moves the pager, at its last page it opens the settings
    let swipes = 0;
    for (; (await activePage(bb3)) === PAGE.MAIN; swipes++) {
        assert.ok(swipes < 12, "the settings never open");
        await swipeLeft(bb3, PAGER);
    }
    assert.ok(swipes > 1, "the first swipe left moves the pager");
    await expectPage(bb3, slot1, "the settings of slot 1, the pager at its last page");
    await backToMainPage(bb3, USER_SWITCH_3);

    // a swipe right moves the pager back now
    await swipeRight(bb3, PAGER);
    await expectPage(bb3, PAGE.MAIN, "a swipe right on the pager that is not at its first page");

    // outside of the pager nothing scrolls
    await swipeRight(bb3, SLOT_NUMBER);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu, from the slot number");
    assert.deepEqual(await bb3.errors(), []);
});

test("the pager of the MIO168+ column view takes the swipes up and down", {
    slots: { 1: "mio168plus" },
    simOnly: true,
    beforeStart: slotView(LAYOUT_3_COLUMNS),
}, async bb3 => {
    await waitForGui(bb3);
    const slot1 = await onlyModuleSettingsPage(bb3);

    // the pages of the pager are one below the other
    const PAGER = [130, 300];
    // the title of the slot is outside of the pager
    const TITLE = [130, 26];

    await swipeDown(bb3, PAGER);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu, the pager at its first page");
    await backToMainPage(bb3, USER_SWITCH_1);

    await swipeUp(bb3, PAGER);
    await expectPage(bb3, PAGE.MAIN, "a swipe up moves the pager");
    await swipeDown(bb3, PAGER);
    await expectPage(bb3, PAGE.MAIN, "a swipe down moves the pager back");

    await swipeUp(bb3, PAGER);
    await expectPage(bb3, PAGE.MAIN, "a swipe up moves the pager again");

    // a flick up from the title, which is near the top of the display
    await drag(bb3, TITLE, [TITLE[0], TITLE[1] - 60], 100);
    await expectPage(bb3, slot1, "the settings of slot 1, from the title");
    await backToMainPage(bb3, USER_SWITCH_3);

    await swipeDown(bb3, TITLE);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu, from the title");
    assert.deepEqual(await bb3.errors(), []);
});

test("a swipe that starts on the output of the DCP405+ view doesn't turn the output on", {
    slots: TWO_MODULES,
    simOnly: true,
}, async bb3 => {
    await waitForGui(bb3);

    // the readout area: a tap there turns the output on
    const OUTPUT = [130, 250];

    await swipeDown(bb3, OUTPUT);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu");
    await backToMainPage(bb3, USER_SWITCH_1);

    await swipeUp(bb3, OUTPUT);
    assert.ok((await activePage(bb3)) < 0, "the settings of slot 1");
    await backToMainPage(bb3, USER_SWITCH_3);

    // canceled: the finger is lifted on the output
    await drag(bb3, OUTPUT, [OUTPUT[0], OUTPUT[1] + 60], 1500);
    await expectPage(bb3, PAGE.MAIN, "the main page is back");

    await sleep(1000);
    assert.equal(await bb3.queryInt("OUTP? (@101)"), 0);

    // the tap: the flow of the module runs OUTPut ON, later on a loaded machine
    await touch(bb3, OUTPUT);
    let output = 0;
    for (let i = 0; i < 20 && output !== 1; i++) {
        output = await bb3.queryInt("OUTP? (@101)");
        if (output !== 1) {
            await sleep(250);
        }
    }
    assert.equal(output, 1);
    assert.deepEqual(await bb3.errors(), []);
});

test("the encoder focus of the main page stays where it was after a swipe that is not finished", {
    slots: { 1: "dcp405plus" },
    simOnly: true,
}, async bb3 => {
    await waitForGui(bb3);

    // display coordinates, slot 1: the first touch of a field gives it the
    // focus, the second one opens the keypad
    const I_SET = [132, 445];
    await touch(bb3, I_SET);
    await expectPage(bb3, PAGE.MAIN, "I SET has the focus");

    // the settings page comes in (its first field takes the focus) and goes back
    await startDrag(bb3, [130, 300], [130, 220], 2000);
    await sleep(1200);
    assert.ok((await activePage(bb3)) < 0, "the settings of slot 1 come in with the finger");
    await sleep(1800);
    await expectPage(bb3, PAGE.MAIN, "the main page is back");

    await touch(bb3, I_SET);
    await expectPage(bb3, PAGE.NUMERIC_KEYPAD, "the keypad of I SET");
    assert.deepEqual(await bb3.errors(), []);
});

////////////////////////////////////////////////////////////////////////////////
// back to the main page

test("a swipe back lifted without a flick before half of the way: the page stays", {
    slots: TWO_MODULES,
    simOnly: true,
}, async bb3 => {
    await waitForGui(bb3);

    await swipeUp(bb3, [130, 400]);
    const settings = await activePage(bb3);
    assert.ok(isModulePage(settings), "the settings of slot 1");
    // 80 px in 2 s
    await drag(bb3, CENTER, [CENTER[0], CENTER[1] + 80], 2000);
    await expectPage(bb3, settings, "the settings of slot 1 are back");
    // a flick goes back
    await swipeDown(bb3, CENTER);
    await expectPage(bb3, PAGE.MAIN, "back from the settings");

    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu");
    await drag(bb3, CENTER, [CENTER[0], CENTER[1] - 80], 2000);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu is back");
    // it works as before
    await touch(bb3, MENU_SETTINGS);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS, "the settings, from the main menu");
    assert.deepEqual(await bb3.errors(), []);
});

test("a swipe back lifted without a flick past half of the way: the swipe is finished", {
    slots: TWO_MODULES,
    simOnly: true,
}, async bb3 => {
    await waitForGui(bb3);

    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu");
    // 300 px in 3 s
    await startDrag(bb3, [400, 400], [400, 100], 3000);
    await sleep(1500);
    await expectPage(bb3, PAGE.MAIN, "the main page is uncovered with the finger");
    await sleep(2500);
    await expectPage(bb3, PAGE.MAIN, "back from the main menu");

    await swipeUp(bb3, [130, 400]);
    assert.ok(isModulePage(await activePage(bb3)), "the settings of slot 1");
    await drag(bb3, [400, 100], [400, 400], 3000);
    await expectPage(bb3, PAGE.MAIN, "back from the settings");
    assert.deepEqual(await bb3.errors(), []);
});

test("the settings opened with user switch 3 are swiped back to the main page", {
    slots: TWO_MODULES,
    simOnly: true,
}, async bb3 => {
    await waitForGui(bb3);
    const slot1 = await slotSettingsPage(bb3, 1);
    const slot2 = await slotSettingsPage(bb3, 2);

    await touchWindow(bb3, USER_SWITCH_3);
    await expectPage(bb3, slot1, "the settings of slot 1, with user switch 3");
    await swipeDown(bb3, CENTER);
    await expectPage(bb3, PAGE.MAIN, "back from the settings opened with user switch 3");

    // user switch 3 twice: the settings of the next slot
    await touchWindow(bb3, USER_SWITCH_3);
    await touchWindow(bb3, USER_SWITCH_3);
    await expectPage(bb3, slot2, "the settings of slot 2, with user switch 3 twice");
    await swipeDown(bb3, CENTER);
    await expectPage(bb3, PAGE.MAIN, "back from the settings of the next slot");

    // the main page is the only page again
    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu");
    assert.deepEqual(await bb3.errors(), []);
});

// "Current limit and OCP" of the DCP405+ settings
const DCP405PLUS_CURRENT_LIMIT = [190, 135];
// the List program tile of the DCP405+ settings page
const DCP405PLUS_LIST_PROGRAM = [690, 80];
// where a swipe down starts on the list editor: right of the column titles
const LIST_EDITOR_TITLE = [680, 175];

test("the function generator opened from the main menu is swiped back to the main page, the swipe to the main menu opens it again", {
    slots: TWO_MODULES,
    simOnly: true,
}, async bb3 => {
    await waitForGui(bb3);

    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu");
    await touch(bb3, MENU_FUNCTION_GENERATOR);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_FUNCTION_GENERATOR, "the function generator");

    await swipeUp(bb3, BOTTOM);
    await expectPage(bb3, PAGE.MAIN, "back from the function generator");
    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.SYS_SETTINGS_FUNCTION_GENERATOR, "the function generator again");

    // again: the pages are kept by every swipe back
    await swipeUp(bb3, BOTTOM);
    await expectPage(bb3, PAGE.MAIN, "back from the function generator again");
    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.SYS_SETTINGS_FUNCTION_GENERATOR, "the function generator once more");

    // it was opened from the main menu: user switch 1 goes back to it
    await touchWindow(bb3, USER_SWITCH_1);
    await waitForPage(bb3, page => page === PAGE.MAIN_MENU, "the main menu, by user switch 1");
    await swipeUp(bb3, CENTER);
    await expectPage(bb3, PAGE.MAIN, "back from the main menu");
    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu is what the swipe opens now");
    assert.deepEqual(await bb3.errors(), []);
});

test("the pages opened from the main menu are swiped back and shown again", {
    slots: TWO_MODULES,
    simOnly: true,
}, async bb3 => {
    await openMqttSettings(bb3);

    await swipeUp(bb3, BOTTOM);
    await expectPage(bb3, PAGE.MAIN, "back from the MQTT settings");
    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.SYS_SETTINGS_MQTT, "the MQTT settings again");

    // the settings under them, then the main menu
    await touchWindow(bb3, USER_SWITCH_1);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS, "the settings, by user switch 1");
    await touchWindow(bb3, USER_SWITCH_1);
    await waitForPage(bb3, page => page === PAGE.MAIN_MENU, "the main menu, by user switch 1");

    // the file manager
    await touch(bb3, MENU_FILES);
    await waitForPage(bb3, page => page === PAGE.FILE_MANAGER, "the file manager");
    await swipeUp(bb3, BOTTOM);
    await expectPage(bb3, PAGE.MAIN, "back from the file manager");
    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.FILE_MANAGER, "the file manager again");
    await touchWindow(bb3, USER_SWITCH_1);
    await waitForPage(bb3, page => page === PAGE.MAIN_MENU, "the main menu, by user switch 1");
    assert.deepEqual(await bb3.errors(), []);
});

test("the pages opened from the settings of a slot are swiped back and opened again for that slot", {
    slots: TWO_MODULES,
    simOnly: true,
}, async bb3 => {
    await waitForGui(bb3);
    const slot2 = await slotSettingsPage(bb3, 2);

    await swipeUp(bb3, [130, 400]);
    const settings = await activePage(bb3);
    assert.ok(isModulePage(settings), "the settings of slot 1");
    await touch(bb3, DCP405PLUS_CURRENT_LIMIT);
    const page = await waitForPage(bb3, page => isModulePage(page) && page !== settings, "the page opened from the settings");

    await swipeDown(bb3, [600, 240]);
    await expectPage(bb3, PAGE.MAIN, "back from the page opened from the settings");

    // slot 2 has its own
    await swipeUp(bb3, [400, 400]);
    await expectPage(bb3, slot2, "the settings of slot 2");
    await swipeDown(bb3, CENTER);
    await expectPage(bb3, PAGE.MAIN, "back from the settings of slot 2");

    await swipeUp(bb3, [130, 400]);
    await expectPage(bb3, page, "the page opened from the settings of slot 1 again");

    // the settings under it
    await touchWindow(bb3, USER_SWITCH_3);
    await waitForPage(bb3, p => p === settings, "the settings of slot 1, by user switch 3");
    await swipeDown(bb3, CENTER);
    await expectPage(bb3, PAGE.MAIN, "back from the settings of slot 1");
    await swipeUp(bb3, [130, 400]);
    await expectPage(bb3, settings, "the settings of slot 1 again");
    assert.deepEqual(await bb3.errors(), []);
});

// Not kept: the calibration procedure. The module leaves the calibration mode
// and turns the output off at once, the page below is shown next time. No
// password is set, so the procedure starts without the keypad.
const SETTINGS_CALIBRATION = [494, 264];
const CALIBRATE = [656, 368];

test("the calibration procedure of a channel ends when another place is shown", {
    slots: TWO_MODULES,
    simOnly: true,
    beforeStart: stateDir => fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), '[security]\n\tcalibrationPasswordHash=""\n'),
}, async bb3 => {
    await bb3.write("INST CH1");
    await waitForGui(bb3);
    await touchWindow(bb3, USER_SWITCH_3);
    await waitForPage(bb3, isModulePage, "the settings of slot 1");
    await touch(bb3, SETTINGS_CALIBRATION);
    await expectPage(bb3, PAGE.CH_SETTINGS_CALIBRATION, "the calibration of the channel");

    const start = async () => {
        await touch(bb3, CALIBRATE);
        await expectPage(bb3, PAGE.CH_SETTINGS_CALIBRATION_EDIT, "the calibration procedure");
        assert.equal(await bb3.query("CAL?"), "1");
        assert.equal(await bb3.query("OUTP?"), "1");
    };
    const expectEnded = async () => {
        assert.equal(await bb3.query("CAL?"), "0");
        assert.equal(await bb3.query("OUTP?"), "0");
    };

    // a swipe back, then user switch 3
    await start();
    await swipeDown(bb3, [100, 100]);
    await expectPage(bb3, PAGE.MAIN, "the main page");
    await expectEnded();
    await touchWindow(bb3, USER_SWITCH_3);
    await expectPage(bb3, PAGE.CH_SETTINGS_CALIBRATION, "the calibration of the channel again");

    // user switch 1
    await start();
    await touchWindow(bb3, USER_SWITCH_1);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu");
    await expectEnded();

    // Back of the procedure
    await touchWindow(bb3, USER_SWITCH_3);
    await expectPage(bb3, PAGE.CH_SETTINGS_CALIBRATION, "the calibration of the channel again");
    await start();
    await touch(bb3, [34, 452]);
    await expectPage(bb3, PAGE.CH_SETTINGS_CALIBRATION, "the calibration of the channel again");
    await expectEnded();
});

test("the list editor opened from the settings is swiped back and shown again with the lists of the channel", {
    slots: { 1: "dcp405plus" },
    simOnly: true,
}, async bb3 => {
    await waitForGui(bb3);
    // the List program tile of the DCP405+ settings is shown in the list mode
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:MODE LIST");
    await bb3.write("CURR:MODE LIST");
    await bb3.write("LIST:VOLT 1,2,3");
    await bb3.write("LIST:CURR 0.1,0.2,0.3");
    await bb3.write("LIST:DWEL 1,1,1");

    await swipeUp(bb3, [130, 400]);
    const settings = await activePage(bb3);
    assert.ok(isModulePage(settings), "the settings of slot 1");
    await touch(bb3, DCP405PLUS_LIST_PROGRAM);
    await waitForPage(bb3, page => page === PAGE.EDIT_LIST, "the list editor");

    await swipeDown(bb3, LIST_EDITOR_TITLE);
    await expectPage(bb3, PAGE.MAIN, "back from the list editor");

    // changed meanwhile: the editor reads the lists of the channel again
    await bb3.write("LIST:VOLT 4,5");
    await bb3.write("LIST:CURR 0.4,0.5");
    await bb3.write("LIST:DWEL 1,1");
    await swipeUp(bb3, [130, 400]);
    await expectPage(bb3, PAGE.EDIT_LIST, "the list editor again");
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        assert.deepEqual(await push.command("SUBS:DISP 60"), []);
        const shownAgain = await stableDisplayImage(push);

        await touchWindow(bb3, USER_SWITCH_3);
        await waitForPage(bb3, page => page === settings, "the settings of slot 1, by user switch 3");

        // as the editor opened now
        await touch(bb3, DCP405PLUS_LIST_PROGRAM);
        await waitForPage(bb3, page => page === PAGE.EDIT_LIST, "the list editor opened again");
        const opened = await stableDisplayImage(push);
        assert.ok(shownAgain.equals(opened), "the list editor shows the changed lists");
    } finally {
        push.close();
    }
    assert.deepEqual(await bb3.errors(), []);
});

test("a swipe to the kept pages that is not finished: the main page comes back, the pages are still kept", {
    slots: TWO_MODULES,
    simOnly: true,
}, async bb3 => {
    await waitForGui(bb3);

    await swipeDown(bb3, [130, 100]);
    await touch(bb3, MENU_FUNCTION_GENERATOR);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_FUNCTION_GENERATOR, "the function generator");
    await swipeUp(bb3, BOTTOM);
    await expectPage(bb3, PAGE.MAIN, "back from the function generator");

    // 80 px in 2 s
    await startDrag(bb3, [130, 100], [130, 180], 2000);
    await sleep(1200);
    await expectPage(bb3, PAGE.SYS_SETTINGS_FUNCTION_GENERATOR, "the function generator comes in with the finger");
    await sleep(1800);
    await expectPage(bb3, PAGE.MAIN, "the main page is back");

    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.SYS_SETTINGS_FUNCTION_GENERATOR, "the function generator");
    assert.deepEqual(await bb3.errors(), []);
});

test("user switch 1 shows the pages left open too, after the main menu closes there are none", {
    slots: TWO_MODULES,
    simOnly: true,
}, async bb3 => {
    await waitForGui(bb3);

    await swipeDown(bb3, [130, 100]);
    await touch(bb3, MENU_FUNCTION_GENERATOR);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_FUNCTION_GENERATOR, "the function generator");
    await swipeUp(bb3, BOTTOM);
    await expectPage(bb3, PAGE.MAIN, "back from the function generator");

    await touchWindow(bb3, USER_SWITCH_1);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_FUNCTION_GENERATOR, "the function generator, by user switch 1");
    await touchWindow(bb3, USER_SWITCH_1);
    await waitForPage(bb3, page => page === PAGE.MAIN_MENU, "the main menu, by user switch 1");
    await touchWindow(bb3, USER_SWITCH_1);
    await waitForPage(bb3, page => page === PAGE.MAIN, "the main page, by user switch 1");

    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu");
    assert.deepEqual(await bb3.errors(), []);
});

test("a page with unsaved changes stays open after a swipe back, its own Back asks", {
    slots: TWO_MODULES,
    simOnly: true,
}, async bb3 => {
    await openMqttSettings(bb3);
    await touch(bb3, MQTT_SWITCH);

    await swipeUp(bb3, BOTTOM);
    await expectPage(bb3, PAGE.MAIN, "back from the MQTT settings, no question");
    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.SYS_SETTINGS_MQTT, "the MQTT settings again");

    // the change is still there
    await touchWindow(bb3, USER_SWITCH_1);
    await waitForPage(bb3, page => page === PAGE.ARE_YOU_SURE_WITH_MESSAGE, "the question");
    await touch(bb3, QUESTION_YES);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS, "the settings, Yes");

    // it is discarded: MQTT is still off, no question
    await touch(bb3, SETTINGS_MQTT);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_MQTT, "the MQTT settings");
    await touchWindow(bb3, USER_SWITCH_1);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS, "the settings, no question");
    assert.deepEqual(await bb3.errors(), []);
});

test("no swipe back from a dialog over the pages", {
    slots: TWO_MODULES,
    simOnly: true,
}, async bb3 => {
    await openMqttSettings(bb3);
    await touch(bb3, MQTT_SWITCH);
    await touchWindow(bb3, USER_SWITCH_1);
    await waitForPage(bb3, page => page === PAGE.ARE_YOU_SURE_WITH_MESSAGE, "the question");

    for (const swipe of [swipeDown, swipeUp, swipeLeft, swipeRight]) {
        await swipe(bb3, [400, 100]);
        await expectPage(bb3, PAGE.ARE_YOU_SURE_WITH_MESSAGE, "a swipe on the question");
    }
    assert.deepEqual(await bb3.errors(), []);
});

const DEMO_PSU = { 1: "demo-psu" };

// the Demo PSU settings are higher than the display: where a swipe up scrolls
// them, and their "Load" field after it
const SETTINGS_SCROLL = [600, 400];
const SETTINGS_LOAD = [400, 172];

test("a swipe down on the settings that are scrolled down scrolls them, at their top it goes back", {
    slots: DEMO_PSU,
    simOnly: true,
}, async bb3 => {
    await waitForGui(bb3);

    await swipeUp(bb3, [130, 400]);
    const settings = await activePage(bb3);
    assert.ok(isModulePage(settings), "the settings of slot 1");

    await swipeUp(bb3, SETTINGS_SCROLL);
    await sleep(1000);
    await expectPage(bb3, settings, "a swipe up scrolls the settings");

    let swipes = 0;
    for (; (await activePage(bb3)) === settings; swipes++) {
        assert.ok(swipes < 6, "the main page never comes back");
        await swipeDown(bb3, [600, 100]);
        await sleep(1000);
    }
    assert.ok(swipes > 1, "the first swipe down scrolls the settings");
    await expectPage(bb3, PAGE.MAIN, "back from the settings at their top");
    assert.deepEqual(await bb3.errors(), []);
});

test("the settings keep their scroll position and the encoder focus after a swipe back that is not finished", {
    slots: DEMO_PSU,
    simOnly: true,
    beforeStart: slotView(LAYOUT_3_ROWS),
}, async bb3 => {
    await waitForGui(bb3);

    await swipeLeft(bb3, [400, 110]);
    const settings = await activePage(bb3);
    assert.ok(isModulePage(settings), "the settings of slot 1");

    // the first touch of a field gives it the focus, the second one opens
    // the keypad
    await swipeUp(bb3, SETTINGS_SCROLL);
    await sleep(1000);
    await touch(bb3, SETTINGS_LOAD);
    await expectPage(bb3, settings, "Load has the focus");

    // the main page comes in (its first field takes the focus) and goes back
    await drag(bb3, [300, 300], [380, 300], 2000);
    await expectPage(bb3, settings, "the settings are back");

    await touch(bb3, SETTINGS_LOAD);
    await expectPage(bb3, PAGE.NUMERIC_KEYPAD, "the keypad of Load");
    assert.deepEqual(await bb3.errors(), []);
});

////////////////////////////////////////////////////////////////////////////////
// the slot settings page: the settings of a slot whose module is in error

// The frames of the module in slot 1 are dropped from MUTE_START_MS after BB3+
// sent the first frame, for MUTE_MS (EEZ_BB3_SIM_MUTE, as in
// module_comm.test.mjs): the slot is put in error, Resync after the silence
// brings the module back.
const MUTE_START_MS = 8000;
const MUTE_MS = 12000;

// Close of the toast "Communication error on slot 1"
const ERROR_TOAST_CLOSE = [398, 145];

// a request to the module of the selected channel: it fails while the module
// is silent and while its slot is in error
async function queryModule(bb3) {
    try {
        await bb3.queryFloat("VOLT?");
    } catch (err) {
        if (!(err instanceof ScpiError)) {
            throw err;
        }
        await bb3.errors();
    }
}

test("the slot settings page takes the place of the settings of a module put in error, and back: over the main page, swiped back", {
    slots: TWO_MODULES,
    simOnly: true,
    beforeStart: showAllOnMainPage(),
    env: { EEZ_BB3_SIM_MUTE: `1:${MUTE_START_MS}:${MUTE_MS}` },
}, async bb3 => {
    const startTime = Date.now();
    await waitForGui(bb3);
    await bb3.write("INST:SEL CH1");

    await swipeUp(bb3, [130, 400]);
    const settings = await activePage(bb3);
    assert.ok(isModulePage(settings), "the settings of slot 1");

    // silent: the requests time out, then the slot is put in error (a toast
    // says so)
    while ((await activePage(bb3)) === settings) {
        assert.ok(Date.now() - startTime < MUTE_START_MS + MUTE_MS, "slot 1 not in error");
        await queryModule(bb3);
        await sleep(100);
    }
    await waitForToast(bb3, "the communication error");
    await touch(bb3, ERROR_TOAST_CLOSE);
    await waitForNoToast(bb3);
    await expectPage(bb3, PAGE.SLOT_SETTINGS, "the slot settings page");
    await swipeDown(bb3, CENTER);
    await expectPage(bb3, PAGE.MAIN, "back from the slot settings page");

    // the settings of the slot in error
    await swipeUp(bb3, [130, 400]);
    await expectPage(bb3, PAGE.SLOT_SETTINGS, "the slot settings page, by a swipe");

    // the module sends again: after Resync its page takes the place
    await sleep(Math.max(0, MUTE_START_MS + MUTE_MS + 500 - (Date.now() - startTime)));
    await bb3.write("DEBU:MOD:RESY 1");
    await waitForPage(bb3, isModulePage, "the settings of slot 1 after Resync");
    await swipeDown(bb3, CENTER);
    await expectPage(bb3, PAGE.MAIN, "back from the settings after Resync");

    // the main page is the only page again
    await swipeDown(bb3, [130, 100]);
    await expectPage(bb3, PAGE.MAIN_MENU, "the main menu");
});

////////////////////////////////////////////////////////////////////////////////
// the widget under the finger

// The frames of the display (push port) while a finger swipes from a widget:
// in none of them the widget is drawn pressed. The screen of the page doesn't
// change on its own.
// point: where the finger starts, on the widget
// pixel: a pixel of the widget off its text, its color tells if the widget is
//     drawn pressed
// off: a point off the widget, across the swipes of the layout
// still: [x, y1, y2], a column of pixels over a text of the page: as it is as
//     long as the screen has not moved
async function checkNotPressedBySwipe(bb3, push, what, { point, pixel, off, still: [stillX, stillY1, stillY2], swipe }) {
    const image = await stableDisplayImage(push);
    const normal = image.pixel(...pixel);
    const column = () => {
        const colors = [];
        for (let y = stillY1; y <= stillY2; y++) {
            colors.push(image.pixel(stillX, y));
        }
        return colors.join();
    };
    const still = column();

    // The pressed color: a finger moved slowly off the widget, across (no
    // swipe that way), and lifted there (no action).
    const page = await activePage(bb3);
    let from = push.frames.length;
    await drag(bb3, point, off, 1500);
    const colors = new Set();
    for (const frame of push.displayFrames(from)) {
        image.apply(frame);
        colors.add(image.pixel(...pixel));
    }
    colors.delete(normal);
    assert.equal(colors.size, 1, `${what}: one pressed color`);
    const [pressed] = colors;
    await expectPage(bb3, page, `${what}: no action from a finger lifted off it`);
    assert.equal(image.pixel(...pixel), normal, `${what}: released`);

    from = push.frames.length;
    await swipe(bb3, point);
    let frames = 0;
    for (const frame of push.displayFrames(from)) {
        image.apply(frame);
        frames++;
        if (column() === still) {
            assert.notEqual(image.pixel(...pixel), pressed, `${what}: drawn pressed in frame ${frames} of the swipe`);
        }
    }
    assert.ok(frames > 5, `${what}: ${frames} frames of the swipe`);
}

test("a swipe that starts on a tile of the main menu or on a row of the settings doesn't draw it pressed", {
    slots: TWO_MODULES,
    simOnly: true,
}, async bb3 => {
    await waitForGui(bb3);
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        assert.deepEqual(await push.command("SUBS:DISP 60"), []);

        // the Ramp & Delay tile of the main menu, the text of Start recording
        await openMainMenu(bb3);
        await checkNotPressedBySwipe(bb3, push, "the Ramp & Delay tile", {
            point: [244, 212],
            pixel: [183, 262],
            off: [400, 212],
            still: [88, 75, 135],
            swipe: swipeUp,
        });
        await expectPage(bb3, PAGE.MAIN, "back from the main menu");

        // "Current limit and OCP" of the DCP405+ settings, the text of Calibration
        await swipeUp(bb3, [130, 400]);
        assert.ok(isModulePage(await activePage(bb3)), "the settings of slot 1");
        await checkNotPressedBySwipe(bb3, push, "the row of the settings", {
            point: [190, 135],
            pixel: [300, 120],
            off: [440, 135],
            still: [500, 250, 280],
            swipe: swipeDown,
        });
        await expectPage(bb3, PAGE.MAIN, "back from the settings");
    } finally {
        push.close();
    }
    assert.deepEqual(await bb3.errors(), []);
});
