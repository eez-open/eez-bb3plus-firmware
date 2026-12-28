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

// The pictures of the protections (src/bb3/gui/protection_pictures.cpp) on the
// protection pages of the DCP405+. With BB3_TEST_PICTURES=<folder> the pages
// are written there.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { openSlotSettings, touch, waitForPage } from "../lib/gui.mjs";
import { PushClient, stableDisplayImage } from "../lib/push.mjs";

// display coordinates: the rows of the module settings, Back
const OCP_ROW = [150, 147];
const OVP_ROW = [150, 218];
const OPP_ROW = [150, 290];
const OTP_ROW = [150, 361];
const BACK = [30, 452];
// the row Type of the voltage protection
const OVP_TYPE = [200, 312];

// the picture on the page, points in it: in the background, in the trip delay,
// on the line of the measured value after the trip (the temperature only falls
// slowly: at its start), the trip
const PICTURE_X = 441;
const PICTURE_Y = 39;
const BACKGROUND = [60, 24];
const DELAY = [180, 130];
const OFF_VALUE = [290, 187];
const START_VALUE = [22, 156];
const TRIP_X = 238;

// the colors of the Dark theme: the ones of the quantities are of the module, the
// temperature has the color of the texts
const VOLTAGE = 0xf5ce30;
const CURRENT = 0xf858a8;
const POWER = 0x80ff80;
const TEMPERATURE = 0xf0f4f8;
const ERROR = 0xf85858;

function checkPicture(image, { color, valueAt = OFF_VALUE, tripY, hasDelay }) {
    const pixel = ([x, y]) => image.pixel(PICTURE_X + x, PICTURE_Y + y);
    assert.equal(pixel(valueAt).toString(16), color.toString(16), "the color of the measured value");
    assert.equal(pixel([TRIP_X, tripY]).toString(16), ERROR.toString(16), "the trip");
    assert.equal(pixel(DELAY) !== pixel(BACKGROUND), hasDelay, "the trip delay");
}

test("protection pictures: OCP, OVP by its type, OPP and OTP of the DCP405+", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const settings = await openSlotSettings(bb3, 1);

    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        assert.deepEqual(await push.command("SUBS:DISP 20"), []);

        const check = async (name, expected) => {
            await sleep(700);
            const image = await stableDisplayImage(push);
            if (process.env.BB3_TEST_PICTURES) {
                fs.writeFileSync(path.join(process.env.BB3_TEST_PICTURES, `protection-${name}.jpg`), await bb3.screenshot());
            }
            checkPicture(image, expected);
        };
        const open = async row => {
            await touch(bb3, row);
            await waitForPage(bb3, page => page !== settings, "the protection page");
        };
        const back = async () => {
            await touch(bb3, BACK);
            await waitForPage(bb3, page => page === settings, "the module settings");
        };

        await open(OCP_ROW);
        await check("ocp", { color: CURRENT, tripY: 70, hasDelay: true });
        await back();

        await open(OVP_ROW);
        assert.equal(await bb3.query("VOLT:PROT:TYPE?"), "HW");
        await check("ovp-hw", { color: VOLTAGE, tripY: 72, hasDelay: false });
        await touch(bb3, OVP_TYPE);
        assert.equal(await bb3.query("VOLT:PROT:TYPE?"), "SW");
        await check("ovp-sw", { color: VOLTAGE, tripY: 52, hasDelay: true });
        await back();

        await open(OPP_ROW);
        await check("opp", { color: POWER, tripY: 56, hasDelay: true });
        await back();

        await open(OTP_ROW);
        await check("otp", { color: TEMPERATURE, valueAt: START_VALUE, tripY: 46, hasDelay: true });
        await back();
    } finally {
        push.close();
    }
    assert.deepEqual(await bb3.errors(), []);
});
