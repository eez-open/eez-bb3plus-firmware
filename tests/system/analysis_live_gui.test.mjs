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
// The live samples on the analysis page (src/bb3/analysis/analysis_view.h): Range | Live, hold,
// the settings, a recording that starts meanwhile, and Live without the recorded samples. The
// simulated module measures a sine of 50 Hz.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, configValue, test } from "../lib/bb3test.mjs";
import { PAGE, drag, openMainMenu, touch, waitForGui, waitForPage, MENU_HISTORY } from "../lib/gui.mjs";
import { DisplayImage, PushClient } from "../lib/push.mjs";

// display coordinates: the menu of the history page
const HISTORY_MENU = [712, 452];
const HISTORY_ANALYSIS = [318, 212];
// the bar
const BACK = [32, 452];
const SIGNAL = [100, 452];
const SPECTRUM = [192, 452];
const RANGE = [519, 452];
const LIVE = [583, 452];
const HOLD = [648, 452];
const MENU = [712, 452];
const RESTART_AVERAGE = [604, 378];
// the button below the message
const LIVE_INSTEAD = [260, 248];
// the settings of Live in the drawer
const setting = i => [650, 72 + 47 * i];
const choice = i => [650, 124 + 56 * i];
const CHOICES_BACK = [544, 72];
const TRACE = 0;
const SAMPLE_RATE = 1;
const TIME = 2;
const AVERAGE = 3;

const CHART_WIDTH = 520;
const CHART_MIDDLE = 230;

const isAnalysis = page => page === PAGE.ANALYSIS;
const isHistory = page => page === PAGE.HISTORY;

const slots = { 1: "dcp405plus" };
const env = { DCP405PLUS_TEST_SINE_HZ: "50" };
const addConfig = text => stateDir => fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), text);

async function openAnalysis(bb3) {
    await openMainMenu(bb3);
    await touch(bb3, MENU_HISTORY);
    await waitForPage(bb3, isHistory, "the history page");
    await sleep(500);
    await touch(bb3, HISTORY_MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_MENU, "the menu");
    await touch(bb3, HISTORY_ANALYSIS);
    await waitForPage(bb3, isAnalysis, "the analysis page");
}

const isColored = pixel => {
    const parts = [pixel >> 16 & 255, pixel >> 8 & 255, pixel & 255];
    return Math.max(...parts) - Math.min(...parts) > 100;
};

// where the trace is in a row of the chart
function coloredInRow(image, y) {
    return Array.from({ length: CHART_WIDTH }, (_, x) => x).filter(x => isColored(image.pixel(x, y)));
}

// how many times the signal goes through the middle of the chart
const crossings = image => coloredInRow(image, CHART_MIDDLE).filter((x, i, all) => i === 0 || x - all[i - 1] > 6).length;

// The image of now: live the display never stops changing.
async function displayImage(push) {
    await sleep(300);
    const image = new DisplayImage();
    push.displayFrames().forEach(frame => image.apply(frame));
    return image;
}

// The period of the stream of a field that was asked for the last time, from the debug log.
function getStreamPeriod(bb3, field) {
    const dir = path.join(bb3.sim.stateDir, "storage", "Debug");
    const files = fs.readdirSync(dir).filter(name => name.endsWith(".jsonl")).sort();
    const log = files.map(name => fs.readFileSync(path.join(dir, name), "utf8")).join("");
    return Number([...log.matchAll(/stream of (\S+), period (\S+) s"/g)].filter(match => match[1] === field).at(-1)?.[2]);
}

async function waitForSampleRate(bb3, sampleRate, what, field = "u.mon") {
    for (const end = Date.now() + 5000; ; await sleep(100)) {
        const period = getStreamPeriod(bb3, field);
        if (Math.abs(period * sampleRate - 1) < 1e-3) {
            return;
        }
        assert.ok(Date.now() < end, `${what}: the period is ${period} s, not of ${sampleRate} SPS`);
    }
}

// the setting of a current, with the list scrolled to its end
const VOLTAGE_AT_END = [650, 213];

// of the history
const SLOW_RATE = 1000;
// of the values on the display only
const SLOWEST_RATE = 200;

test("analysis page: live, hold, the settings of Live, a recording", {
    slots, env, simOnly: true,
    beforeStart: addConfig("[history_view]\n\ttimePerDivision=0.5\n\tdrawerIsOpen=1\n[analysis]\n\tdrawerTab=1\n")
}, async bb3 => {
    await waitForGui(bb3);
    // the periods of the streams are logged
    await bb3.write("DEBU:LOG:LEV 3");
    await sleep(3000);
    await openAnalysis(bb3);
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    await push.command("SUBS:DISP 30");

    // four periods, and they stand still: each analysis ends where the signal rises
    await touch(bb3, LIVE);
    await sleep(1500);
    let image = await displayImage(push);
    assertNear(crossings(image), 8, { abs: 1 });
    const curve = coloredInRow(image, CHART_MIDDLE - 80);
    await sleep(1000);
    image = await displayImage(push);
    const later = coloredInRow(image, CHART_MIDDLE - 80);
    assertNear(later[0], curve[0], { abs: 2 });
    await waitForSampleRate(bb3, 16000, "live");

    // the spectrum: up to H40.5, 2025 Hz
    await touch(bb3, SPECTRUM);
    await sleep(500);
    image = await displayImage(push);
    const peak = coloredInRow(image, 200);
    assertNear((peak[0] + peak.at(-1)) / 2, 50 / 2025 * CHART_WIDTH, { abs: 3 });

    // the settings
    for (const [index, choiceIndex, name, value] of [[SAMPLE_RATE, 1, "liveSampleRate", 2000], [TIME, 1, "liveTime", 0.5], [AVERAGE, 2, "liveAverage", 2]]) {
        await touch(bb3, setting(index));
        await touch(bb3, choice(choiceIndex));
        await touch(bb3, CHOICES_BACK);
        assert.equal(Number(await configValue(bb3, "analysis", name, String(value))), value, name);
    }
    await sleep(1000);
    // the axis is up to half the sample rate now
    image = await displayImage(push);
    const nearer = coloredInRow(image, 200);
    assertNear((nearer[0] + nearer.at(-1)) / 2, 50 / 1000 * CHART_WIDTH, { abs: 3 });

    // held: the stream is slow again, the views still work
    await waitForSampleRate(bb3, 2000, "another sample rate");
    await touch(bb3, HOLD);
    await waitForSampleRate(bb3, SLOW_RATE, "hold");
    await touch(bb3, SIGNAL);
    image = await displayImage(push);
    assert.ok(crossings(image) >= 7, `${crossings(image)}`);
    await touch(bb3, HOLD);
    await waitForSampleRate(bb3, 2000, "it goes on");

    // the average can be restarted: the item of the menu is enabled
    await touch(bb3, MENU);
    await waitForPage(bb3, page => page === PAGE.ANALYSIS_MENU, "the menu");
    await touch(bb3, RESTART_AVERAGE);
    await waitForPage(bb3, isAnalysis, "the analysis page after the menu");
    await waitForSampleRate(bb3, 2000, "still live");

    // a recording doesn't end it
    for (const command of ['SENS:DLOG:ITEM1 "U",(@101)', "SENS:DLOG:PER 0.001", 'INIT:DLOG "/Recordings/one.dlog"']) {
        await bb3.write(command);
    }
    await sleep(1500);
    await waitForPage(bb3, isAnalysis, "still the analysis page");
    image = await displayImage(push);
    assert.ok(crossings(image) >= 7, `${crossings(image)}`);
    await bb3.write("ABOR:DLOG");
    await sleep(500);

    // the recorded samples again
    await touch(bb3, RANGE);
    await waitForSampleRate(bb3, SLOW_RATE, "range");
    await touch(bb3, LIVE);
    await waitForSampleRate(bb3, 2000, "live again");
    // without the page the stream is slow again
    await touch(bb3, BACK);
    await waitForPage(bb3, isHistory, "the history page");
    await waitForSampleRate(bb3, SLOW_RATE, "after the page");
    push.close();
    assert.deepEqual(await bb3.errors(), []);
});

test("analysis page: live without a history", {
    slots, env, simOnly: true,
    // the folder can't be made
    beforeStart: stateDir => {
        fs.writeFileSync(path.join(stateDir, "history"), "");
        addConfig("[history_view]\n\tdrawerIsOpen=1\n[analysis]\n\tdrawerTab=1\n")(stateDir);
    }
}, async bb3 => {
    await waitForGui(bb3);
    await bb3.write("DEBU:LOG:LEV 3");
    for (const command of ["INST:SEL CH1", "VOLT 5", "CURR 1", "OUTP ON,(@101)"]) {
        await bb3.write(command);
    }
    await openAnalysis(bb3);
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    await push.command("SUBS:DISP 30");
    let image = await displayImage(push);
    assert.equal(crossings(image), 0);
    await touch(bb3, LIVE_INSTEAD);
    await sleep(1500);
    image = await displayImage(push);
    assertNear(crossings(image), 8, { abs: 1 });

    // the power, from the streams of U and I
    await touch(bb3, setting(TRACE));
    await touch(bb3, choice(2));
    await sleep(1500);
    image = await displayImage(push);
    assertNear(crossings(image), 8, { abs: 1 });

    // the voltage of a current has its own stream, as fast as the one of the current
    await touch(bb3, CHOICES_BACK);
    await touch(bb3, setting(TRACE));
    await touch(bb3, choice(1));
    await touch(bb3, CHOICES_BACK);
    await waitForSampleRate(bb3, 16000, "the current", "i.mon");
    // the one of the power has ended
    await waitForSampleRate(bb3, SLOWEST_RATE, "without the voltage");
    await drag(bb3, [650, 380], [650, 100]);
    await sleep(500);
    await touch(bb3, VOLTAGE_AT_END);
    await touch(bb3, choice(1));
    assert.equal(await configValue(bb3, "analysis", "voltageField", '"u.mon"'), '"u.mon"');
    await waitForSampleRate(bb3, 16000, "the voltage");
    await touch(bb3, choice(0));
    await waitForSampleRate(bb3, SLOWEST_RATE, "no voltage again");
    push.close();
    assert.deepEqual(await bb3.errors(), []);
});
