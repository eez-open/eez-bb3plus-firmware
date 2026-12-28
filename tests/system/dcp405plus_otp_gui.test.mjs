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

// The page of the overtemperature protection of the DCP405+: opened from the
// module settings and, after a trip, from the slot views, the settings on it,
// Clear protection, and a module without a temperature sensor. With BB3_TEST_PICTURES=<folder> the pages
// are written there.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import {
    KEYPAD_CANCEL,
    PAGE,
    USER_SWITCH_3,
    activePage,
    enterOnKeypad,
    isModulePage,
    openSlotSettings,
    showAllOnMainPage,
    touch,
    touchWindow,
    waitForGui,
    waitForNoToast,
    waitForPage,
    waitForToast,
} from "../lib/gui.mjs";

const options = { slots: { 1: "dcp405plus" }, simOnly: true };

// display coordinates: the rows of the module settings, the rows of the page, Back
const OPP_ROW = [150, 290];
const OTP_ROW = [150, 361];
const STATE = [370, 71];
const LEVEL = [200, 136];
const DELAY = [200, 201];
const CLEAR = [200, 266];
const BACK = [30, 452];
// Close of the message of a refused value above the keypad, and of a tripped
// protection
const TOAST_CLOSE = [400, 145];
const FAULT_CONFIRM = [400, 145];

// the message is above the pages until it is confirmed
async function confirmFault(bb3) {
    await waitForToast(bb3, "the tripped protection");
    // it slides in, the touches meanwhile are lost
    await sleep(500);
    await touch(bb3, FAULT_CONFIRM);
    await waitForNoToast(bb3);
}

const isTripped = async bb3 => (await bb3.queryInt("SYST:TEMP:PROT:TRIP? (@101)")) === 1;

async function waitForTripped(bb3, tripped) {
    for (const end = Date.now() + 5000; await isTripped(bb3) !== tripped; ) {
        assert.ok(Date.now() < end, tripped ? "the OTP didn't trip" : "the OTP is not cleared");
        await sleep(100);
    }
}

async function openOtpPage(bb3) {
    const settings = await openSlotSettings(bb3, 1);
    await touch(bb3, OTP_ROW);
    const page = await waitForPage(bb3, id => id !== settings, "the page of the OTP");
    return { settings, page };
}

// The first touch of a row focuses it, a touch of the focused row opens the keypad.
async function openKeypad(bb3, row) {
    await touch(bb3, row);
    if (await activePage(bb3) !== PAGE.NUMERIC_KEYPAD) {
        await touch(bb3, row);
    }
    assert.equal(await activePage(bb3), PAGE.NUMERIC_KEYPAD);
}

async function picture(bb3, name) {
    if (process.env.BB3_TEST_PICTURES) {
        fs.writeFileSync(path.join(process.env.BB3_TEST_PICTURES, `otp-${name}.jpg`), await bb3.screenshot());
    }
}

test("OTP page: the state, the level and the delay", options, async bb3 => {
    const { settings, page } = await openOtpPage(bb3);
    await picture(bb3, "settings");

    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:STAT? (@101)"), 1);
    await touch(bb3, STATE);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:STAT? (@101)"), 0);
    await picture(bb3, "off");
    await touch(bb3, STATE);
    assert.equal(await bb3.queryInt("SYST:TEMP:PROT:STAT? (@101)"), 1);

    for (const { row, query, value, tooHigh } of [
        { row: LEVEL, query: "SYST:TEMP:PROT? (@101)", value: "72.5", tooHigh: "101" },
        { row: DELAY, query: "SYST:TEMP:PROT:DEL? (@101)", value: "12", tooHigh: "301" }
    ]) {
        const before = await bb3.queryFloat(query);
        await openKeypad(bb3, row);
        await picture(bb3, `keypad-${value}`);
        await enterOnKeypad(bb3, tooHigh);
        assertNear(await bb3.queryFloat(query), before);
        await touch(bb3, TOAST_CLOSE);
        await touch(bb3, KEYPAD_CANCEL);
        await waitForPage(bb3, id => id === page, "the page of the OTP");

        await openKeypad(bb3, row);
        await enterOnKeypad(bb3, value);
        await waitForPage(bb3, id => id === page, "the page of the OTP");
        assertNear(await bb3.queryFloat(query), parseFloat(value));
    }
    await picture(bb3, "changed");

    await touch(bb3, BACK);
    await waitForPage(bb3, id => id === settings, "the module settings");
    assert.deepEqual(await bb3.errors(), []);
});

test("OTP page: Clear protection after a trip", options, async bb3 => {
    await bb3.write("SYST:TEMP:PROT 50,(@101)");
    await bb3.write("SYST:TEMP:PROT:DEL 0.5,(@101)");
    await bb3.write("SIMU:TEMP 55,(@101)");
    await waitForTripped(bb3, true);
    await confirmFault(bb3);

    const settings = await openSlotSettings(bb3, 1);
    await picture(bb3, "tripped-settings");
    await touch(bb3, OTP_ROW);
    await waitForPage(bb3, id => id !== settings, "the page of the OTP");
    await picture(bb3, "tripped");

    await bb3.write("SIMU:TEMP 25,(@101)");
    await sleep(500);
    assert.ok(await isTripped(bb3));
    await touch(bb3, CLEAR);
    await waitForTripped(bb3, false);
    assert.deepEqual(await bb3.errors(), []);
});

test("OTP page: a module without a temperature sensor", { ...options, env: { DCP405PLUS_SENSOR_FAULT: "1" } }, async bb3 => {
    const { page } = await openOtpPage(bb3);
    await sleep(1500);
    await picture(bb3, "no-sensor");

    // nothing is measured, so nothing trips
    await bb3.write("SYST:TEMP:PROT:DEL 0,(@101)");
    await bb3.write("SIMU:TEMP 90,(@101)");
    await sleep(1000);
    assert.equal(await isTripped(bb3), false);
    assert.equal(await activePage(bb3), page);
    assert.deepEqual(await bb3.errors(), []);
});

// the layouts of the main page, a point in the slot view of slot 1 where it
// shows the fault
for (const { name, layout, fault } of [
    { name: "column", layout: 0, fault: [130, 230] },
    { name: "row", layout: 2, fault: [300, 110] },
    { name: "max", layout: 4, fault: [400, 200] }
]) {
    test(`${name} view: a tap on the fault opens the page of the protection that tripped, OTP or OPP`, {
        ...options,
        beforeStart: showAllOnMainPage(`layout=${layout}`)
    }, async bb3 => {
        await waitForGui(bb3);

        // the ids of the pages, opened from the module settings
        await touchWindow(bb3, USER_SWITCH_3);
        const settings = await waitForPage(bb3, isModulePage, "the module settings");
        const pages = {};
        for (const [protection, row] of [["OPP", OPP_ROW], ["OTP", OTP_ROW]]) {
            await touch(bb3, row);
            pages[protection] = await waitForPage(bb3, id => id !== settings, `the page of the ${protection}`);
            await touch(bb3, BACK);
            await waitForPage(bb3, id => id === settings, "the module settings");
        }
        assert.notEqual(pages.OPP, pages.OTP);
        await touchWindow(bb3, USER_SWITCH_3);
        await waitForPage(bb3, id => id === PAGE.MAIN, "the main page");

        const checkFault = async protection => {
            await confirmFault(bb3);
            await picture(bb3, `fault-${name}-${protection}`);
            await touch(bb3, fault);
            assert.equal(await waitForPage(bb3, isModulePage, `the page of the ${protection}`), pages[protection]);
            await touch(bb3, BACK);
            await waitForPage(bb3, id => id === PAGE.MAIN, "the main page");
        };

        await bb3.write("SYST:TEMP:PROT 50,(@101)");
        await bb3.write("SYST:TEMP:PROT:DEL 0,(@101)");
        await bb3.write("SIMU:TEMP 55,(@101)");
        await waitForTripped(bb3, true);
        await checkFault("OTP");
        await bb3.write("SIMU:TEMP 25,(@101)");
        await sleep(500);
        await bb3.write("OUTP:PROT:CLE (@101)");
        await waitForTripped(bb3, false);

        // 10 W into the load, over the level of 5 W
        await bb3.write("INST:SEL CH1");
        await bb3.write("SIMU:LOAD 10");
        await bb3.write("VOLT 10");
        await bb3.write("CURR 2");
        await bb3.write("POW:PROT 5");
        await bb3.write("POW:PROT:DEL 1");
        await bb3.write("POW:PROT:STAT ON");
        await bb3.write("OUTP ON");
        await checkFault("OPP");
        assert.equal(await bb3.queryInt("POW:PROT:TRIP?"), 1);
        assert.deepEqual(await bb3.errors(), []);
    });
}
