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

// The actions of user switches 1 and 3 by default, Main menu and Module
// settings, show the main menu and the settings page of the first slot the main
// page shows (the page the slot button of the main menu opens). Each user
// switch can have any action (the last part of the file). The main menu and the
// settings of each slot are shown with the pages opened from them that were
// left open. While the pages of the switch are shown, a click goes back one
// page, to the main page at the end; a page with unsaved changes asks first.
// Otherwise a click shows the pages of the switch at once, the pages shown stay
// open. User switch 2, Slot view configuration by default, opens the slot view
// configuration only from the main page, from any other page (the slot view
// configuration too) it shows the main page. User switch 3
// clicked again within 2 s, without a touch of the display or the encoder in
// between, shows the settings of the next slot shown, after the last one the
// main page. The page of a module has a negative id, which depends on the
// order the assets were first used, so the id of each slot's settings page is
// taken from the main menu first.
//
// The main menu and the settings of a slot are also shown and left with the
// page swipes (main_page_swipe_gui.test.mjs). With a click of the user switch
// the screens move the same way: the main menu comes in from above (the slots
// in columns, max) or from the left (the slots in rows), the settings from
// below or from the right, the old screen goes out on the other side, and they
// go out to the same side. A click that goes back one page moves that page out
// to the right.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { configValue, test } from "../lib/bb3test.mjs";
import {
    DISPLAY_X,
    DISPLAY_Y,
    INTERNAL_PAGE,
    MENU_FILES,
    MENU_SETTINGS,
    PAGE,
    USER_SWITCH_1,
    USER_SWITCH_2,
    USER_SWITCH_3,
    USER_SWITCH_4,
    activePage,
    isModulePage,
    openMainMenu,
    openSlotSettings,
    showAllOnMainPage,
    slotSettingsPage,
    touch,
    touchWindow,
    waitForGui,
    waitForPage,
} from "../lib/gui.mjs";
import { DisplayImage, PushClient, slideScreens } from "../lib/push.mjs";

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

// the main page shows the slots from this one (0 the first) in 3 columns
function scrollPosition(position) {
    return stateDir => {
        fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), `[slot_view]\n\tscrollPosition=${position}\n`);
    };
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
    await press(bb3, USER_SWITCH_2, PAGE.MAIN, "the main page");
    await press(bb3, USER_SWITCH_2, PAGE.SLOT_VIEW_CONFIGURATION, "the slot view configuration");
    await press(bb3, USER_SWITCH_3, slot1, "the settings of slot 1");
    await press(bb3, USER_SWITCH_1, PAGE.MAIN_MENU, "the main menu");
    await press(bb3, USER_SWITCH_1, PAGE.MAIN, "the main page");

    // the settings opened with a swipe
    assert.equal(await openSlotSettings(bb3, 1), slot1);
    await press(bb3, USER_SWITCH_2, PAGE.MAIN, "the main page");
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

    await openMainMenu(bb3);
    await touch(bb3, MENU_FILES);
    await waitForPage(bb3, p => p === PAGE.FILE_MANAGER, "the file manager");
    await press(bb3, USER_SWITCH_1, PAGE.MAIN_MENU, "the main menu");
    await press(bb3, USER_SWITCH_1, PAGE.MAIN, "the main page");
    assert.deepEqual(await bb3.errors(), []);
});

test("a user switch whose page is not shown shows its page at once, the pages before stay open", { simOnly: true }, async bb3 => {
    await openMqttSettings(bb3);
    // user switch 2 from a page that is not the main page: the main page
    await press(bb3, USER_SWITCH_2, PAGE.MAIN, "the main page");
    await press(bb3, USER_SWITCH_2, PAGE.SLOT_VIEW_CONFIGURATION, "the slot view configuration");
    // the main page under it
    await press(bb3, USER_SWITCH_2, PAGE.MAIN, "the main page again");
    await press(bb3, USER_SWITCH_1, PAGE.SYS_SETTINGS_MQTT, "the MQTT settings");
    assert.deepEqual(await bb3.errors(), []);
});

test("a user switch goes back over the pages above its page, then the main page stays", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    // the List program tile is shown in the list mode
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:MODE LIST");
    await bb3.write("CURR:MODE LIST");

    const slot1 = await openSlotSettings(bb3, 1);

    async function openListEditor() {
        await touch(bb3, DCP405PLUS_LIST_PROGRAM);
        await waitForPage(bb3, p => p === PAGE.EDIT_LIST, "the list editor");
    }

    await openListEditor();
    await press(bb3, USER_SWITCH_3, slot1, "the settings of slot 1");
    await press(bb3, USER_SWITCH_3, PAGE.MAIN, "the main page");

    // another switch: its page at once, the list editor stays open
    await press(bb3, USER_SWITCH_3, slot1, "the settings of slot 1");
    await openListEditor();
    await press(bb3, USER_SWITCH_1, PAGE.MAIN_MENU, "the main menu");
    await press(bb3, USER_SWITCH_1, PAGE.MAIN, "the main page");
    await press(bb3, USER_SWITCH_3, PAGE.EDIT_LIST, "the list editor again");
    await press(bb3, USER_SWITCH_2, PAGE.MAIN, "the main page, by user switch 2");
    await press(bb3, USER_SWITCH_3, PAGE.EDIT_LIST, "the list editor once more");
    assert.deepEqual(await bb3.errors(), []);
});

test("a user switch that goes back from a page with unsaved changes asks first", { simOnly: true }, async bb3 => {
    // to the page of the switch: the changes stay, no question
    await openMqttSettings(bb3);
    await touch(bb3, MQTT_SWITCH);
    await press(bb3, USER_SWITCH_2, PAGE.MAIN, "the main page, by user switch 2");
    await press(bb3, USER_SWITCH_1, PAGE.SYS_SETTINGS_MQTT, "the MQTT settings");

    // one page back
    await press(bb3, USER_SWITCH_1, PAGE.ARE_YOU_SURE_WITH_MESSAGE, "the question");
    await touch(bb3, QUESTION_NO);
    await waitForPage(bb3, p => p === PAGE.SYS_SETTINGS_MQTT, "the MQTT settings, No");
    await press(bb3, USER_SWITCH_1, PAGE.ARE_YOU_SURE_WITH_MESSAGE, "the question again");
    await touch(bb3, QUESTION_YES);
    await waitForPage(bb3, p => p === PAGE.SYS_SETTINGS, "the settings, Yes");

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
    const slot2 = await slotSettingsPage(bb3, 2, { title: [133, 26] });

    await press(bb3, USER_SWITCH_3, slot2, "the settings of slot 2");
});

test("user switch 3 skips an empty slot", { slots: { 2: "demo-psu" }, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    const slot2 = await slotSettingsPage(bb3, 2);

    await press(bb3, USER_SWITCH_3, slot2, "the settings of slot 2");
});

test("user switch 3 does nothing when the slots shown are empty", { slots: { 5: "demo-psu" }, simOnly: true, beforeStart: showAllOnMainPage() }, async bb3 => {
    await waitForGui(bb3);
    assert.equal(await activePage(bb3), PAGE.MAIN);

    await touchWindow(bb3, USER_SWITCH_3);
    assert.equal(await activePage(bb3), PAGE.MAIN);
});

test("user switch 3 without a module installed shows a page with a message, a click or its Home icon closes it", { slots: {}, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    assert.equal(await activePage(bb3), PAGE.MAIN);

    await click(bb3, USER_SWITCH_3, PAGE.NO_MODULE_SETTINGS, "the page without a module");
    await click(bb3, USER_SWITCH_3, PAGE.MAIN, "the main page");

    await press(bb3, USER_SWITCH_3, PAGE.NO_MODULE_SETTINGS, "the page without a module");
    await touch(bb3, [34, 452]);
    await waitForPage(bb3, p => p === PAGE.MAIN, "the main page");

    // the other places
    await press(bb3, USER_SWITCH_3, PAGE.NO_MODULE_SETTINGS, "the page without a module");
    await press(bb3, USER_SWITCH_1, PAGE.MAIN_MENU, "the main menu");
    await press(bb3, USER_SWITCH_3, PAGE.NO_MODULE_SETTINGS, "the page without a module");
    await press(bb3, USER_SWITCH_2, PAGE.MAIN, "the main page");
    assert.deepEqual(await bb3.errors(), []);
});

////////////////////////////////////////////////////////////////////////////////
// the screens move as with the page swipes and the animations of the pages

const LAYOUT_3_ROWS = 2;

// the duration of the animations and the layout of the main page
function config({ animationsDuration, layout = 0 }) {
    return stateDir => {
        fs.appendFileSync(
            path.join(stateDir, "storage", "config.txt"),
            `[display]\n\tanimationsDuration=${animationsDuration}\n[slot_view]\n\tlayout=${layout}\n`
        );
    };
}

// long enough for many frames with the screens on the way
const SLOW_ANIMATIONS = 0.5;

// The display of a push client subscribed to it, kept frame by frame.
class Display {
    constructor(push) {
        this.push = push;
        this.image = new DisplayImage();
        this.next = 0;
    }

    static async connect(bb3) {
        const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
        assert.deepEqual(await push.command("SUBS:DISP 60"), []);
        // the first frame is the whole display
        for (const end = Date.now() + 10000; push.displayFrames().length === 0; ) {
            assert.ok(Date.now() < end, "no display frame");
            await sleep(50);
        }
        return new Display(push);
    }

    // the images after each of the frames that came since the last call
    newImages() {
        const frames = this.push.displayFrames(this.next);
        this.next = this.push.frames.length;
        return frames.map(frame => {
            this.image.apply(frame);
            return this.image.clone();
        });
    }

    // A click of the user switch, after which the active page is `page`. The
    // screens of the display frames from the click on: the old screen, the
    // new one and the images between them. The display doesn't change when
    // it is called (1 s after the last click or touch).
    async click(bb3, userSwitch, page, what) {
        this.newImages();
        const oldImage = this.image.clone();
        await bb3.write(`SIMU:TOUCH ${userSwitch[0]},${userSwitch[1]}`);
        // the click of 150 ms and the animation, well within the 2 s of the
        // next click of user switch 3
        await sleep(1200);
        const images = this.newImages();
        assert.equal(await activePage(bb3), page, what);
        assert.ok(images.length > 0, `${what}: the display has changed`);
        return { oldImage, newImage: images.at(-1), images };
    }

    // The click moves the old screen out and the new one in after it ("up",
    // "down", "left", "right": the way they move).
    async clickSlides(bb3, userSwitch, direction, page, what) {
        const { oldImage, newImage, images } = await this.click(bb3, userSwitch, page, what);
        const extent = direction === "up" || direction === "down" ? newImage.height : newImage.width;
        const offsets = [];
        for (const [i, image] of images.entries()) {
            const { offset, match, isSure } = slideScreens(image, oldImage, newImage, direction);
            // the pages are live: the old one has no encoder focus anymore,
            // the values change
            assert.ok(match >= 0.8, `${what}: frame ${i + 1} is not the two screens moved ${direction} (${offset} px, ${match.toFixed(3)})`);
            if (isSure || i === images.length - 1) {
                offsets.push(offset);
            }
        }
        const onTheWay = offsets.filter(offset => offset > 0 && offset < extent);
        assert.ok(onTheWay.length >= 4, `${what}: ${onTheWay.length} frames with the screens on the way ${direction} (${offsets.join(" ")})`);
        assert.deepEqual(offsets, [...offsets].sort((a, b) => a - b), `${what}: the screens move one way (${offsets.join(" ")})`);
        assert.equal(offsets.at(-1), extent, `${what}: the new screen at the end`);
    }

    // The click moves no screens: no frame is the two screens with one of them
    // on its way. (The first frames of a page can differ from the page as it
    // is 1 s later: a module page gets its values.)
    async clickShows(bb3, userSwitch, page, what) {
        const { oldImage, newImage, images } = await this.click(bb3, userSwitch, page, what);
        for (const direction of ["up", "down", "left", "right"]) {
            const extent = direction === "up" || direction === "down" ? newImage.height : newImage.width;
            for (const [i, image] of images.entries()) {
                const { offset, match } = slideScreens(image, oldImage, newImage, direction);
                assert.ok(
                    offset === 0 || offset === extent || match < 0.9,
                    `${what}: frame ${i + 1} is the two screens moved ${direction} (${offset} px, ${match.toFixed(3)})`
                );
            }
        }
    }

    close() {
        this.push.close();
    }
}

// the settings of slot 1 and 2 stay shown for more than the 2 s in which a
// click of user switch 3 goes on to the next slot
const AFTER_NEXT_SLOT_CLICK_MS = 1500;

test("user switches 1 and 3 move the screens the way of the page swipes, the slots in columns", {
    slots: TWO_MODULES,
    simOnly: true,
    beforeStart: config({ animationsDuration: SLOW_ANIMATIONS }),
}, async bb3 => {
    await waitForGui(bb3);
    const slot1 = await slotSettingsPage(bb3, 1);
    const slot2 = await slotSettingsPage(bb3, 2);
    const display = await Display.connect(bb3);
    try {
        // the main menu comes from above and goes back up
        await display.clickSlides(bb3, USER_SWITCH_1, "down", PAGE.MAIN_MENU, "the main menu");
        await display.clickSlides(bb3, USER_SWITCH_1, "up", PAGE.MAIN, "the main menu closed");

        // the settings come from below, also those of the next slot, and go
        // back down
        await display.clickSlides(bb3, USER_SWITCH_3, "up", slot1, "the settings of slot 1");
        await display.clickSlides(bb3, USER_SWITCH_3, "up", slot2, "the settings of slot 2");
        await display.clickSlides(bb3, USER_SWITCH_3, "down", PAGE.MAIN, "the settings closed after the last slot");

        await display.clickSlides(bb3, USER_SWITCH_3, "up", slot1, "the settings of slot 1 again");
        await sleep(AFTER_NEXT_SLOT_CLICK_MS);
        await display.clickSlides(bb3, USER_SWITCH_3, "down", PAGE.MAIN, "the settings closed");

        // one in place of the other: the main menu is above the settings
        await display.clickSlides(bb3, USER_SWITCH_3, "up", slot1, "the settings of slot 1");
        await display.clickSlides(bb3, USER_SWITCH_1, "down", PAGE.MAIN_MENU, "the main menu from the settings");
        await display.clickSlides(bb3, USER_SWITCH_3, "up", slot1, "the settings from the main menu");
        await sleep(AFTER_NEXT_SLOT_CLICK_MS);
        await display.clickSlides(bb3, USER_SWITCH_3, "down", PAGE.MAIN, "the settings closed");
    } finally {
        display.close();
    }
    assert.deepEqual(await bb3.errors(), []);
});

test("user switches 1 and 3 move the screens the way of the page swipes, the slots in rows", {
    slots: TWO_MODULES,
    simOnly: true,
    beforeStart: config({ animationsDuration: SLOW_ANIMATIONS, layout: LAYOUT_3_ROWS }),
}, async bb3 => {
    await waitForGui(bb3);
    const slot1 = await slotSettingsPage(bb3, 1, { from: [400, 110], left: true });
    const display = await Display.connect(bb3);
    try {
        // the main menu comes from the left, the settings from the right
        await display.clickSlides(bb3, USER_SWITCH_1, "right", PAGE.MAIN_MENU, "the main menu");
        await display.clickSlides(bb3, USER_SWITCH_1, "left", PAGE.MAIN, "the main menu closed");
        await display.clickSlides(bb3, USER_SWITCH_3, "left", slot1, "the settings of slot 1");
        await sleep(AFTER_NEXT_SLOT_CLICK_MS);
        await display.clickSlides(bb3, USER_SWITCH_3, "right", PAGE.MAIN, "the settings closed");
    } finally {
        display.close();
    }
    assert.deepEqual(await bb3.errors(), []);
});

test("a click that goes back one page moves the page out to the right, the popup of user switch 2 moves no screens", {
    slots: { 1: "dcp405plus" },
    simOnly: true,
    beforeStart: config({ animationsDuration: SLOW_ANIMATIONS }),
}, async bb3 => {
    // the List program tile is shown in the list mode
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:MODE LIST");
    await bb3.write("CURR:MODE LIST");
    await waitForGui(bb3);
    const display = await Display.connect(bb3);
    try {
        // back from the Files page to the main menu under it
        await openMainMenu(bb3);
        await touch(bb3, MENU_FILES);
        await waitForPage(bb3, p => p === PAGE.FILE_MANAGER, "the Files page");
        await display.clickSlides(bb3, USER_SWITCH_1, "right", PAGE.MAIN_MENU, "back to the main menu");

        // back from the list editor to the settings of the slot under it
        await touchWindow(bb3, USER_SWITCH_3);
        const slot1 = await waitForPage(bb3, isModulePage, "the settings of slot 1");
        await touch(bb3, DCP405PLUS_LIST_PROGRAM);
        await waitForPage(bb3, p => p === PAGE.EDIT_LIST, "the list editor");
        await display.clickSlides(bb3, USER_SWITCH_3, "right", slot1, "back to the settings of slot 1");
        await sleep(AFTER_NEXT_SLOT_CLICK_MS);
        await display.clickSlides(bb3, USER_SWITCH_3, "down", PAGE.MAIN, "the settings closed");

        // the page of user switch 2 is a popup, it fades in and out
        await display.clickShows(bb3, USER_SWITCH_2, PAGE.SLOT_VIEW_CONFIGURATION, "the slot view configuration");
        await display.clickShows(bb3, USER_SWITCH_2, PAGE.MAIN, "the slot view configuration closed");
        await display.clickSlides(bb3, USER_SWITCH_1, "down", PAGE.MAIN_MENU, "the main menu");
        // user switch 2 from the main menu: the main page, as user switch 1
        await display.clickSlides(bb3, USER_SWITCH_2, "up", PAGE.MAIN, "the main page from the main menu");
    } finally {
        display.close();
    }
    assert.deepEqual(await bb3.errors(), []);
});

test("user switches 1 and 3 move no screens with the animations off", {
    slots: TWO_MODULES,
    simOnly: true,
    beforeStart: config({ animationsDuration: 0 }),
}, async bb3 => {
    await waitForGui(bb3);
    const slot1 = await slotSettingsPage(bb3, 1);
    const display = await Display.connect(bb3);
    try {
        await display.clickShows(bb3, USER_SWITCH_1, PAGE.MAIN_MENU, "the main menu");
        await display.clickShows(bb3, USER_SWITCH_1, PAGE.MAIN, "the main menu closed");
        await display.clickShows(bb3, USER_SWITCH_3, slot1, "the settings of slot 1");
    } finally {
        display.close();
    }
    assert.deepEqual(await bb3.errors(), []);
});

////////////////////////////////////////////////////////////////////////////////
// the action of each user switch: selected with a long press of the switch (or
// a click while it has none) or in the user switch settings, each action but
// None on one user switch only

// persist_conf::UserSwitchAction
const ACTION = {
    NONE: 0,
    MAIN_MENU: 1,
    SLOT_VIEW_CONFIGURATION: 2,
    MODULE_SETTINGS: 3,
    HOME: 4,
    ENCODER_STEP: 5,
    SCREENSHOT: 6,
    INHIBIT: 9,
};

// the popup of the actions, in the middle of the display: item i
const actionItem = i => [400, 45 + 56 * i];
// the User switches tile of the System Settings, the dropdown of user switch n
// on its page and item i of the list of the dropdown
const SETTINGS_USER_SWITCHES = [498, 263];
const switchDropdown = n => [560, 71 + 65 * (n - 1)];
const dropdownItem = i => [660, 45 + 56 * i];

function userSwitchActions(actions) {
    return stateDir => {
        let text = "[user_switch]\n";
        for (const [n, action] of Object.entries(actions)) {
            text += `\taction${n}=${action}\n`;
        }
        fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), text);
    };
}

// a long press of user switch n as a remote GUI does it
async function longPress(bb3, n) {
    await bb3.write(`DISP:SWIT ${n},1`);
    await sleep(1500);
    await bb3.write(`DISP:SWIT ${n},0`);
    await waitForPage(bb3, p => p === INTERNAL_PAGE.SELECT_FROM_ENUM, `the actions of user switch ${n}`);
}

async function selectAction(bb3, item, page, what) {
    await touch(bb3, actionItem(item));
    await waitForPage(bb3, p => p === page, what);
}

test("the default actions: the main menu, the slot view configuration, the module settings, the encoder step", { slots: { 1: "demo-psu" }, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    const settings = await slotSettingsPage(bb3, 1);
    await press(bb3, USER_SWITCH_1, PAGE.MAIN_MENU, "the main menu, by user switch 1");
    await press(bb3, USER_SWITCH_2, PAGE.MAIN, "the main page, by user switch 2");
    await press(bb3, USER_SWITCH_2, PAGE.SLOT_VIEW_CONFIGURATION, "the slot view configuration, by user switch 2");
    await press(bb3, USER_SWITCH_3, settings, "the settings of slot 1, by user switch 3");
    await press(bb3, USER_SWITCH_3, PAGE.MAIN, "the main page, by user switch 3");
    // the encoder step of the focused value of the main page
    await press(bb3, USER_SWITCH_4, INTERNAL_PAGE.SELECT_FROM_ENUM, "the encoder steps, by user switch 4");
    await press(bb3, USER_SWITCH_4, PAGE.MAIN, "the main page, by user switch 4");
    assert.deepEqual(await bb3.errors(), []);
});

test("a long press of any user switch selects its action, without the actions of the other user switches", { simOnly: true }, async bb3 => {
    await waitForGui(bb3);

    // user switch 2: None, Slot view configuration, Home/Back, Encoder step
    // is on user switch 4, so Screenshot is next
    await longPress(bb3, 2);
    await selectAction(bb3, 3, PAGE.MAIN, "the main page, after the selection");
    assert.equal(await configValue(bb3, "user_switch", "action2", `${ACTION.SCREENSHOT}`), `${ACTION.SCREENSHOT}`);

    // the slot view configuration is free now: user switch 4 takes it (None,
    // Slot view configuration, ...)
    await longPress(bb3, 4);
    await selectAction(bb3, 1, PAGE.MAIN, "the main page, after the selection");
    assert.equal(await configValue(bb3, "user_switch", "action4", `${ACTION.SLOT_VIEW_CONFIGURATION}`), `${ACTION.SLOT_VIEW_CONFIGURATION}`);
    await press(bb3, USER_SWITCH_4, PAGE.SLOT_VIEW_CONFIGURATION, "the slot view configuration, by user switch 4");
    await press(bb3, USER_SWITCH_4, PAGE.MAIN, "the main page, by user switch 4");

    // a click of any user switch closes the popup
    await longPress(bb3, 1);
    await press(bb3, USER_SWITCH_3, PAGE.MAIN, "the main page, the popup closed by user switch 3");
    assert.equal(await configValue(bb3, "user_switch", "action1", `${ACTION.MAIN_MENU}`), `${ACTION.MAIN_MENU}`);
    assert.deepEqual(await bb3.errors(), []);
});

test("a long touch of a user switch of the simulator front panel selects its action", { simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    await bb3.write(`SIMU:TOUCH ${USER_SWITCH_3[0]},${USER_SWITCH_3[1]},${USER_SWITCH_3[0]},${USER_SWITCH_3[1]},1500`);
    await waitForPage(bb3, p => p === INTERNAL_PAGE.SELECT_FROM_ENUM, "the actions of user switch 3");
    // None
    await selectAction(bb3, 0, PAGE.MAIN, "the main page, after the selection");
    assert.equal(await configValue(bb3, "user_switch", "action3", `${ACTION.NONE}`), `${ACTION.NONE}`);

    // without an action a click opens the popup
    await press(bb3, USER_SWITCH_3, INTERNAL_PAGE.SELECT_FROM_ENUM, "the actions of user switch 3, by its click");
    await press(bb3, USER_SWITCH_3, PAGE.MAIN, "the main page, the popup closed");
    assert.deepEqual(await bb3.errors(), []);
});

test("the user switch settings: a dropdown per user switch, without the actions of the other user switches", { slots: { 1: "demo-psu" }, simOnly: true }, async bb3 => {
    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await waitForPage(bb3, p => p === PAGE.SYS_SETTINGS, "the settings");
    await touch(bb3, SETTINGS_USER_SWITCHES);
    await waitForPage(bb3, p => p === PAGE.SYS_SETTINGS_USER_SWITCHES, "the user switch settings");

    // user switch 1: None, Main menu, Home/Back, Screenshot (Encoder step is
    // on user switch 4), ...
    await touch(bb3, switchDropdown(1));
    await waitForPage(bb3, p => p === INTERNAL_PAGE.SELECT_FROM_ENUM, "the actions of user switch 1");
    await touch(bb3, dropdownItem(3));
    await waitForPage(bb3, p => p === PAGE.SYS_SETTINGS_USER_SWITCHES, "the user switch settings");
    assert.equal(await configValue(bb3, "user_switch", "action1", `${ACTION.SCREENSHOT}`), `${ACTION.SCREENSHOT}`);

    // user switch 4: None, Main menu (free now), ...
    await touch(bb3, switchDropdown(4));
    await waitForPage(bb3, p => p === INTERNAL_PAGE.SELECT_FROM_ENUM, "the actions of user switch 4");
    await touch(bb3, dropdownItem(1));
    await waitForPage(bb3, p => p === PAGE.SYS_SETTINGS_USER_SWITCHES, "the user switch settings");
    assert.equal(await configValue(bb3, "user_switch", "action4", `${ACTION.MAIN_MENU}`), `${ACTION.MAIN_MENU}`);

    // the main menu is shown (the settings were opened from it): user switch 4
    // goes back one page
    await press(bb3, USER_SWITCH_4, PAGE.SYS_SETTINGS, "the settings, by user switch 4");
    assert.deepEqual(await bb3.errors(), []);
});

test("an action on two user switches in /config.txt stays on the first one", {
    simOnly: true,
    beforeStart: userSwitchActions({ 2: ACTION.MAIN_MENU, 4: ACTION.HOME }),
}, async bb3 => {
    await waitForGui(bb3);
    assert.equal(await configValue(bb3, "user_switch", "action2", `${ACTION.NONE}`), `${ACTION.NONE}`);
    assert.equal(await configValue(bb3, "user_switch", "action4", `${ACTION.HOME}`), `${ACTION.HOME}`);
    await press(bb3, USER_SWITCH_1, PAGE.MAIN_MENU, "the main menu, by user switch 1");
    await press(bb3, USER_SWITCH_2, INTERNAL_PAGE.SELECT_FROM_ENUM, "the actions of user switch 2, it has none");
});

test("the inhibit by the user ends when no user switch has the action Inhibit", {
    slots: { 1: "dcp405plus" },
    simOnly: true,
    beforeStart: userSwitchActions({ 4: ACTION.INHIBIT }),
}, async bb3 => {
    await waitForGui(bb3);
    await bb3.write("INST:SEL CH1");
    await bb3.write("OUTP ON");
    await touchWindow(bb3, USER_SWITCH_4);
    assert.equal(await bb3.queryInt("SYST:INH?"), 1);

    // another user switch changes: still inhibited
    await longPress(bb3, 2);
    // None, Slot view configuration, Home/Back, Encoder step
    await selectAction(bb3, 3, PAGE.MAIN, "the main page, after the selection");
    assert.equal(await configValue(bb3, "user_switch", "action2", `${ACTION.ENCODER_STEP}`), `${ACTION.ENCODER_STEP}`);
    assert.equal(await bb3.queryInt("SYST:INH?"), 1);

    // user switch 4 gets None: the inhibit ends, the outputs stay off
    await longPress(bb3, 4);
    await selectAction(bb3, 0, PAGE.MAIN, "the main page, after the selection");
    assert.equal(await bb3.queryInt("SYST:INH?"), 0);
    assert.equal(await bb3.queryInt("OUTP?"), 0);
    assert.deepEqual(await bb3.errors(), []);
});
