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

// The calibration pages: Calibration in the settings of a slot shows the calibrated values
// of all the channels of the module, Calibrate starts one calibration of the module. The
// values are calibrated one after another, step by step, and saved with one remark.
// In the simulators AIN3 of the BIO2210 measures AOUT1, AIN3 of the MIO168+ AOUT3.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import {
    DISPLAY_X,
    DISPLAY_Y,
    PAGE,
    USER_SWITCH_3,
    enterOnKeypad,
    isModulePage,
    touch,
    touchWindow,
    waitForGui,
    waitForPage,
    waitForToast,
} from "../lib/gui.mjs";

// Calibration in the settings
const CALIBRATION = { dcp405plus: [494, 264], bio2210: [660, 199], mio168plus: [600, 229] };

const BACK_ICON = [34, 452];
// Calibrate, Save
const BAR_BUTTON = [714, 452];
const savedTile = i => [200 + 384 * (i % 2), 80 + 80 * Math.floor(i / 2)];
const USE_SWITCH = [408, 238];

const sessionTile = i => [200 + 384 * (i % 2), 112 + 80 * Math.floor(i / 2)];

const BACK = [90, 384];
const NEXT = [660, 384];
const DONE = [390, 384];
const NEXT_VALUE = [630, 384];
const LEVEL = [660, 139];
const VALUE = [660, 235];

// All changes will be lost
const NO = [448, 306];
const YES = [576, 306];

const TEXT_KEYPAD_Q = [98, 215];
const TEXT_KEYPAD_OK = [678, 407];

const NO_VALUE = -1;
const NOT_CALIBRATED = 0;
const CALIBRATED = 1;
const NOT_USED = 2;
const NEW_POINTS = 3;

// the calibration starts without the keypad for the password
const options = module => ({
    slots: { 1: module },
    simOnly: true,
    beforeStart: stateDir => fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), '[security]\n\tcalibrationPasswordHash=""\n'),
});

const expectPage = (bb3, page, what) => waitForPage(bb3, p => p === page, what);

async function waitFor(bb3, query, expected) {
    let answer;
    for (let i = 0; i < 60; i++) {
        answer = await bb3.query(query);
        if (answer === String(expected)) {
            return;
        }
        await sleep(50);
    }
    assert.equal(answer, String(expected), query);
}

async function openCalibration(bb3, module) {
    await waitForGui(bb3);
    await touchWindow(bb3, USER_SWITCH_3);
    await waitForPage(bb3, isModulePage, "the settings");
    await touch(bb3, CALIBRATION[module]);
    await expectPage(bb3, PAGE.CALIBRATION, "the calibration of the module");
}

async function startCalibration(bb3) {
    await touch(bb3, BAR_BUTTON);
    await expectPage(bb3, PAGE.CALIBRATION_SESSION, "the module is calibrated");
}

const states = async bb3 => (await bb3.query("CAL:VAL:STAT?")).split(",").map(Number);
const points = async (bb3, value = 0) => (await bb3.query(`CAL:POIN:CAT? ${value}`)).split(",").map(Number);

// Next of a point: what a voltmeter shows needs some time to be read
async function next(bb3) {
    await sleep(700);
    await touch(bb3, NEXT);
}

async function enterOn(bb3, field, text) {
    await touch(bb3, field);
    await enterOnKeypad(bb3, text);
    await expectPage(bb3, PAGE.CALIBRATION_VALUE, "the value is entered");
}

async function save(bb3) {
    await touch(bb3, BAR_BUTTON);
    await touch(bb3, TEXT_KEYPAD_Q);
    // the message is shown only for a short time
    await bb3.write(`SIMU:TOUCH ${TEXT_KEYPAD_OK[0] + DISPLAY_X},${TEXT_KEYPAD_OK[1] + DISPLAY_Y}`);
    assert.equal(await waitForToast(bb3, "the calibration is saved"), "Calibration saved");
    await expectPage(bb3, PAGE.CALIBRATION, "the saved calibration");
}

test("calibration GUI: several inputs of the BIO2210 with one remark", { ...options("bio2210"), timeout: 120000 }, async bb3 => {
    const AIN3 = "INST:SEL (@105)";
    const AIN4 = "INST:SEL (@106)";
    const apply = async (output, voltage) => {
        await bb3.write(`INST:SEL (@${output})`);
        await bb3.write(`VOLT ${voltage}`);
    };

    await openCalibration(bb3, "bio2210");
    await startCalibration(bb3);
    await bb3.write(AIN3);
    assert.equal(await bb3.query("CAL?"), "1");

    await touch(bb3, sessionTile(2));
    await expectPage(bb3, PAGE.CALIBRATION_VALUE, "AIN3 is calibrated");
    assert.equal(await bb3.queryInt("CAL:VAL?"), NO_VALUE);
    await touch(bb3, NEXT);
    assert.equal(await bb3.queryInt("CAL:VAL?"), 0);

    // Next does nothing until what the voltmeter shows is entered
    await apply(111, 1);
    await next(bb3);
    await bb3.write(AIN3);
    let taken = await points(bb3);
    assert.ok(isNaN(taken[1]), "the first point is not measured");
    // the voltmeter shows 1.1023 V, the input measures 1 V
    await enterOn(bb3, LEVEL, "1.1023");
    await next(bb3);

    // the voltage was not changed: Next does nothing
    await enterOn(bb3, LEVEL, "9.9012");
    await next(bb3);
    taken = await points(bb3);
    assertNear(taken[1], 1, { abs: 0.01 });
    assert.ok(isNaN(taken[3]), "the second point is not measured");
    await apply(111, 9);
    await next(bb3);
    await bb3.write(AIN3);
    taken = await points(bb3);
    taken.forEach((value, i) => assertNear(value, [1.1023, 1, 9.9012, 9][i], { abs: 0.01 }));
    assert.equal(await bb3.queryInt("CAL:VAL?"), NO_VALUE);

    // the next one without going back to the list
    await touch(bb3, NEXT_VALUE);
    await touch(bb3, NEXT);
    await bb3.write(AIN4);
    assert.equal(await bb3.queryInt("CAL:VAL?"), 0);
    for (const voltage of [1, 9]) {
        await apply(112, voltage);
        await enterOn(bb3, LEVEL, `${voltage}`);
        await next(bb3);
    }
    await touch(bb3, DONE);
    await expectPage(bb3, PAGE.CALIBRATION_SESSION, "the list again");

    await save(bb3);
    for (const channel of [AIN3, AIN4]) {
        await bb3.write(channel);
        assert.deepEqual(await states(bb3), [CALIBRATED]);
        assert.equal(await bb3.queryStr("CAL:REM?"), "q");
    }
    assert.equal(await bb3.query("CAL?"), "0");

    // the saved calibration: used or not
    await touch(bb3, savedTile(3));
    await expectPage(bb3, PAGE.CALIBRATION_SAVED, "the calibration of AIN4");
    await touch(bb3, USE_SWITCH);
    assert.deepEqual(await states(bb3), [NOT_USED]);
    await touch(bb3, USE_SWITCH);
    assert.deepEqual(await states(bb3), [CALIBRATED]);
    await touch(bb3, BACK_ICON);
    await expectPage(bb3, PAGE.CALIBRATION, "the calibration of the module");

    // calibrated again: about the same points, but not 1.1023 V, and to be entered again
    await startCalibration(bb3);
    await touch(bb3, sessionTile(2));
    await touch(bb3, NEXT);
    await bb3.write(AIN3);
    assertNear(await bb3.queryFloat("CAL:POIN:LEV?"), 1.1);
    await apply(111, 1);
    await next(bb3);
    await bb3.write(AIN3);
    assert.ok(isNaN((await points(bb3))[1]), "the first point is not measured");
    await bb3.write('CAL OFF,""');
    assert.deepEqual(await bb3.errors(), []);
});

test("calibration GUI: the voltage of the DCP405+ needs the CV mode", { ...options("dcp405plus"), timeout: 120000 }, async bb3 => {
    await bb3.write("INST CH1");
    // the load takes more current than the calibration of the voltage allows
    await bb3.write("SIMU:SLOT:LOAD 1,RES");
    await bb3.write("SIMU:SLOT:LOAD:PAR 1,RES,0.1");
    await bb3.write("SIMU:SLOT:LOAD:STAT 1,1");
    await openCalibration(bb3, "dcp405plus");
    await startCalibration(bb3);
    assert.equal(await bb3.query("OUTP?"), "0");
    await touch(bb3, sessionTile(0));
    assert.equal(await bb3.query("OUTP?"), "0");
    await touch(bb3, NEXT);
    assert.equal(await bb3.query("OUTP?"), "1");
    await waitFor(bb3, "OUTP:MODE?", '"CC"');

    // in the CC mode Next does nothing; the entered 0.302 is in V as shown, not in mV
    await enterOn(bb3, VALUE, "0.302");
    await next(bb3);
    assert.ok(isNaN((await points(bb3))[1]), "the first point is not taken");
    await bb3.write("SIMU:SLOT:LOAD:STAT 1,0");
    await waitFor(bb3, "OUTP:MODE?", '"CV"');
    await next(bb3);
    assertNear((await points(bb3))[1], 0.302, { abs: 1e-4 });

    await enterOn(bb3, VALUE, "38.02");
    await next(bb3);
    assert.equal(await bb3.query("OUTP?"), "0");
    assert.deepEqual(await states(bb3), [NEW_POINTS, NOT_CALIBRATED, NOT_CALIBRATED]);
    await touch(bb3, DONE);
    await save(bb3);
    assert.deepEqual(await states(bb3), [CALIBRATED, NOT_CALIBRATED, NOT_CALIBRATED]);
    assert.deepEqual(await bb3.errors(), []);
});

test("calibration GUI: the output is turned off, the module ends the calibration", { ...options("dcp405plus"), timeout: 120000 }, async bb3 => {
    await bb3.write("INST CH1");
    await bb3.write("SIMU:SLOT:LOAD:STAT 1,0");
    await openCalibration(bb3, "dcp405plus");
    await startCalibration(bb3);
    await touch(bb3, sessionTile(0));
    await touch(bb3, NEXT);
    await enterOn(bb3, VALUE, "0.302");
    await next(bb3);
    assertNear((await points(bb3))[1], 0.302, { abs: 1e-4 });

    // back in the first step, without the points
    await bb3.write("OUTP OFF");
    assert.match(await waitForToast(bb3, "the output was turned off"), /^The output was turned off/);
    await expectPage(bb3, PAGE.CALIBRATION_VALUE, "the value is still calibrated");
    assert.ok(isNaN((await points(bb3))[1]), "the first point is dropped");
    assert.equal(await bb3.query("CAL?"), "1");

    // the Back of the first point, then of the page
    await touch(bb3, [400, 200]);
    await touch(bb3, NEXT);
    assert.equal(await bb3.query("OUTP?"), "1");
    await touch(bb3, BACK);
    assert.equal(await bb3.query("OUTP?"), "0");

    await bb3.write('CAL OFF,""');
    await expectPage(bb3, PAGE.CALIBRATION, "the pages of the calibration are closed");
    assert.match(await waitForToast(bb3, "the calibration was ended"), /was ended/);
    assert.deepEqual(await bb3.errors(), []);
});

test("calibration GUI: new points are not lost without a question", { ...options("mio168plus"), timeout: 120000 }, async bb3 => {
    const applyToAin3 = async voltage => {
        await bb3.write("INST:SEL (@109)");
        await bb3.write(`VOLT ${voltage}`);
    };
    await openCalibration(bb3, "mio168plus");
    await startCalibration(bb3);
    await bb3.write("INST:SEL (@105)");
    // AIN3 Voltage +-48 V
    await touch(bb3, sessionTile(5));
    await touch(bb3, NEXT);
    assert.equal(await bb3.queryInt("CAL:VAL?"), 1);
    for (const voltage of [1, 9]) {
        await applyToAin3(voltage);
        await enterOn(bb3, LEVEL, `${voltage}`);
        await next(bb3);
    }
    await touch(bb3, DONE);
    await expectPage(bb3, PAGE.CALIBRATION_SESSION, "the list again");
    await bb3.write("INST:SEL (@105)");
    assert.deepEqual(await states(bb3), [NOT_CALIBRATED, NEW_POINTS, NOT_CALIBRATED]);

    await touch(bb3, BACK_ICON);
    await expectPage(bb3, PAGE.ARE_YOU_SURE_WITH_MESSAGE, "a question first");
    await touch(bb3, NO);
    await expectPage(bb3, PAGE.CALIBRATION_SESSION, "the calibration goes on");
    assert.deepEqual(await states(bb3), [NOT_CALIBRATED, NEW_POINTS, NOT_CALIBRATED]);

    await touch(bb3, BACK_ICON);
    await touch(bb3, YES);
    await expectPage(bb3, PAGE.CALIBRATION, "the calibration of the module");
    assert.equal(await bb3.query("CAL?"), "0");
    assert.deepEqual(await states(bb3), [NOT_CALIBRATED, NOT_CALIBRATED, NOT_CALIBRATED]);
    assert.deepEqual(await bb3.errors(), []);
});
