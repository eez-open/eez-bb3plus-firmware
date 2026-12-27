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

// The keys of the numeric keypad that follow from the range of the value: min, max (∞ without an upper
// limit) and +/-, with def in the place of a +/- that has nothing to do (DeviceNumericKeypad::init in
// src/bb3/gui/keypad.cpp).

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import {
    KEYPAD, KEYPAD_OK, MENU_SETTINGS, MENU_START_RECORDING, MENU_TRIGGER, PAGE, activePage, openMainMenu, touch, waitForPage
} from "../lib/gui.mjs";

// display coordinates: the keys of the numeric keypad
const KEY_UNIT = [541, 224];
const KEY_MAX = [541, 288];
const KEY_MIN = [541, 352];
const KEY_SIGN = [447, 352];
// the rows of the page Start recording and Set of its bar
const DURATION = [600, 210];
const SET = [698, 452];

const slots = { 1: "dcp405plus" };

// a folder for the pictures of the keypads, to look at them
const PICTURES = process.env.BB3_TEST_PICTURES;

async function picture(bb3, name) {
    if (PICTURES) {
        fs.writeFileSync(path.join(PICTURES, `${name}.jpg`), await bb3.screenshot());
    }
}

// The first touch can only move the encoder focus to the value.
async function openKeypad(bb3, row) {
    for (let i = 0; i < 2 && (await activePage(bb3)) !== PAGE.NUMERIC_KEYPAD; i++) {
        await touch(bb3, row);
    }
    await waitForPage(bb3, page => page === PAGE.NUMERIC_KEYPAD, "the keypad");
}

test("numeric keypad: a recording without an end", { slots, simOnly: true }, async bb3 => {
    const openPage = async () => {
        await openMainMenu(bb3);
        await touch(bb3, MENU_START_RECORDING);
        await waitForPage(bb3, page => page === PAGE.DLOG_PARAMS, "Start recording");
    };

    await openPage();
    await openKeypad(bb3, DURATION);
    await picture(bb3, "duration");
    await touch(bb3, KEY_MAX);
    await waitForPage(bb3, page => page === PAGE.DLOG_PARAMS, "the infinity key");
    await picture(bb3, "duration-infinity");
    await touch(bb3, SET);
    assert.equal(await bb3.query("SENS:DLOG:TIME?"), "inf");

    // it runs until it is stopped
    await bb3.write('SENS:DLOG:ITEM1 "U",(@101)');
    await bb3.write('INIT:DLOG "/Recordings/endless.dlog"');
    await sleep(3000);
    const state = async () => (await bb3.query("SENS:HIST:REC:CAT?")).match(/RUNNING|ARMED|DONE/)?.[0];
    assert.equal(await state(), "RUNNING");
    await bb3.write("ABOR:DLOG");
    for (const end = Date.now() + 10000; (await state()) !== "DONE"; await sleep(100)) {
        assert.ok(Date.now() < end, "the recording is not done");
    }

    // and back to a number; +/- does nothing, the duration is not negative
    await openPage();
    await openKeypad(bb3, DURATION);
    await picture(bb3, "duration-again");
    await touch(bb3, KEYPAD[5]);
    await touch(bb3, KEY_SIGN);
    await touch(bb3, KEYPAD_OK);
    await waitForPage(bb3, page => page === PAGE.DLOG_PARAMS, "OK");
    await touch(bb3, SET);
    assert.equal(await bb3.queryFloat("SENS:DLOG:TIME?"), 5);
    assert.deepEqual(await bb3.errors(), []);
});

test("numeric keypad: min, max and no sign of the trigger delay", { slots, simOnly: true }, async bb3 => {
    const TRIGGER_DELAY = [400, 137];
    const set = async (name, ...keys) => {
        await openMainMenu(bb3);
        await touch(bb3, MENU_TRIGGER);
        await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_TRIGGER, "the trigger settings");
        await openKeypad(bb3, TRIGGER_DELAY);
        await picture(bb3, `trigger-delay-${name}`);
        for (const key of keys) {
            await touch(bb3, key);
        }
        await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_TRIGGER, "the keypad is closed");
        await touch(bb3, SET);
        return await bb3.queryFloat("TRIG:DEL?");
    };
    assert.equal(await set("max", KEY_MAX), 3600);
    assert.equal(await set("min", KEY_MIN), 0);
    assert.equal(await set("sign", KEYPAD[7], KEY_SIGN, KEYPAD_OK), 7);
    assert.deepEqual(await bb3.errors(), []);
});

test("numeric keypad: def in the place of +/-, next to the unit key", { slots, simOnly: true }, async bb3 => {
    const SETTINGS_TEMPERATURE = [106, 161];
    // the row Trip delay of the SYSMCU, 0 to 300 s
    const TRIP_DELAY = [400, 416];
    const delay = () => bb3.queryFloat("SYST:TEMP:PROT:DEL? SYSMCU");
    const isTemperaturePage = page => page === PAGE.SYS_SETTINGS_TEMPERATURE;
    const defaultDelay = await delay();

    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await touch(bb3, SETTINGS_TEMPERATURE);
    await waitForPage(bb3, isTemperaturePage, "the temperature settings");

    // s -> ms
    await openKeypad(bb3, TRIP_DELAY);
    await picture(bb3, "trip-delay");
    await touch(bb3, KEY_UNIT);
    for (const key of [KEYPAD[5], KEYPAD[0], KEYPAD[0]]) {
        await touch(bb3, key);
    }
    await picture(bb3, "trip-delay-ms");
    await touch(bb3, KEYPAD_OK);
    await waitForPage(bb3, isTemperaturePage, "OK");
    assert.equal(await delay(), 0.5);

    await openKeypad(bb3, TRIP_DELAY);
    await touch(bb3, KEY_SIGN);
    await waitForPage(bb3, isTemperaturePage, "the def key");
    assert.equal(await delay(), defaultDelay);
    assert.deepEqual(await bb3.errors(), []);
});
