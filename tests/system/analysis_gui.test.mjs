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

// The analysis page (src/bb3/analysis/analysis_view.h): the signal, the spectrum and the
// harmonics of a trace of the history page, the cursor, the zoom and the setup. The live
// samples are in analysis_live_gui.test.mjs. The signal is a DLOG file made here, so that its
// harmonics are known. What the chart shows is read from the image of the display.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { MAINS_WAVEFORM, ROW_TYPE_INTERVAL, ROW_TYPE_POINT, SCALE_TYPE_LOGARITHMIC, WAVEFORM, makeWaveform, readRecording } from "../lib/dlog.mjs";
import {
    KEYPAD_OK, KEYPAD, PAGE, activePage, drag, openHistory, pinch, touch, waitForGui, waitForNoToast, waitForPage, waitForToast
} from "../lib/gui.mjs";
import { PushClient, stableDisplayImage } from "../lib/push.mjs";
import { fileEdits } from "../lib/saved_view.mjs";

// display coordinates: the bar of the history page and its menus
const HISTORY_MENU = [712, 452];
const FILE_ANALYSIS = [318, 266];
const HISTORY_ANALYSIS = [318, 212];
// the list of Measure: a row of it, the second trace after the time and the seven rows of the first one
const measureRow = i => [650, 224 + 31 * i];
const SECOND_TRACE_ROW = 9;
// the bar
const BACK = [32, 452];
const SIGNAL = [100, 452];
const SPECTRUM = [192, 452];
const HARMONICS = [307, 452];
const ZOOM_OUT = [398, 452];
const ZOOM_IN = [450, 452];
const MENU = [712, 452];
const DRAWER = [770, 452];
// the menu, and the button of the toast
const SAVE_SAMPLES = [604, 210];
const SAVE_SPECTRUM = [604, 266];
const CHOOSE_TRACE = [604, 322];
const RESTART_AVERAGE = [604, 378];
const TOAST_BUTTON = [399, 160];
// the drawer: the tabs, a setting, the header and a choice of a setting
const SETUP = [730, 24];
const setting = i => [650, 72 + 47 * i];
const CHOICES_BACK = [544, 72];
const choice = i => [650, 124 + 56 * i];
const TRACE = 0;
const METHOD = 1;
const UP_TO = 2;
const FUNDAMENTAL = 3;
const THD = 4;
// only of a current
const VOLTAGE = 5;
const LIMITS = 6;
// with the list of the settings of a current at its end
const LAST_SCALE = 5;

const UNIT_HERTZ = 16;

// the chart beside the drawer
const CHART_WIDTH = 520;
const CHART_TOP = 48;
const CHART_BOTTOM = 408;

const isAnalysis = page => page === PAGE.ANALYSIS;
const isHistory = page => page === PAGE.HISTORY;

// The settings are kept in the file.
const FILE = "/Recordings/wave.dlog";
const VIEW_SIGNAL = 0;
const VIEW_SPECTRUM = 1;
const VIEW_HARMONICS = 2;
const getSetting = ({ spectrum, drawer }, name) => ({
    view: () => (!spectrum?.isShown ? VIEW_SIGNAL : spectrum.isHarmonics ? VIEW_HARMONICS : VIEW_SPECTRUM),
    drawerIsOpen: () => drawer?.isAnalysisOpen,
    drawerTab: () => drawer?.analysisTab
})[name]?.() ?? spectrum?.[name];
const checkSetting = async (bb3, name, expected) =>
    assert.equal(getSetting(await fileEdits(bb3, FILE, edits => getSetting(edits, name) === expected) ?? {}, name), expected, name);

const FREQUENCY = WAVEFORM.frequency;
async function openWaveform(bb3, waveform = WAVEFORM) {
    await bb3.write(`DISP:DLOG "${await makeWaveform(bb3, waveform)}"`);
    await waitForPage(bb3, isHistory, "the file");
    await sleep(500);
}

async function openAnalysisOfFile(bb3) {
    await touch(bb3, HISTORY_MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_FILE_MENU, "the menu of the file");
    await touch(bb3, FILE_ANALYSIS);
    await waitForPage(bb3, isAnalysis, "the analysis page");
}

async function choose(bb3, settingIndex, choiceIndex) {
    await touch(bb3, setting(settingIndex));
    await touch(bb3, choice(choiceIndex));
    await touch(bb3, CHOICES_BACK);
}

// of a line of a trace: not of the grid, of a text or of the area below the line
function isColored(pixel) {
    const parts = [pixel >> 16 & 255, pixel >> 8 & 255, pixel & 255];
    return Math.max(...parts) - Math.min(...parts) > 100;
}

// Where the traces are in the row of the chart: [{ from, to }], with at least gap pixels
// between them.
function runsInRow(image, y, gap = 1) {
    const runs = [];
    for (let x = 0; x < CHART_WIDTH; x++) {
        if (isColored(image.pixel(x, y))) {
            if (runs.length > 0 && x - runs.at(-1).to <= gap) {
                runs.at(-1).to = x;
            } else {
                runs.push({ from: x, to: x });
            }
        }
    }
    return runs;
}

function countInColumn(image, x, color) {
    let count = 0;
    for (let y = CHART_TOP; y < CHART_BOTTOM; y++) {
        count += image.pixel(x, y) === color ? 1 : 0;
    }
    return count;
}

// The numbers of the harmonics from 1.5, or with the scale in dB from 0.5, to the last one and a half over the chart.
const harmonicX = (number, last, from = 1.5) => Math.round((number - from) / (last + 0.5 - from) * CHART_WIDTH);

async function chooseScale(bb3, choiceIndex) {
    await drag(bb3, [650, 400], [650, 100]);
    await choose(bb3, LAST_SCALE, choiceIndex);
    await drag(bb3, [650, 100], [650, 400]);
    await checkSetting(bb3, "isLinearScale", choiceIndex === 1);
}

test("analysis page: the signal, the spectrum and the harmonics of a file, the setup", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    await openWaveform(bb3);
    await openAnalysisOfFile(bb3);
    await touch(bb3, SETUP);
    await checkSetting(bb3, "drawerTab", 1);
    await choose(bb3, TRACE, 1);

    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    await push.command("SUBS:DISP 30");

    // the harmonics below half the sample rate, up to H9
    await touch(bb3, HARMONICS);
    await checkSetting(bb3, "view", VIEW_HARMONICS);
    const LAST = 9;
    let image = await stableDisplayImage(push);

    // in dB of the first one: the third one is 6 dB below it, the fifth one 12 dB
    const barColor = image.pixel(harmonicX(1, LAST, 0.5), CHART_BOTTOM - 20);
    const heightInDecibels = number => countInColumn(image, harmonicX(number, LAST, 0.5), barColor);
    const SIX_DECIBELS = heightInDecibels(3) - heightInDecibels(5);
    assert.ok(SIX_DECIBELS >= 10, `${SIX_DECIBELS}`);
    assertNear(heightInDecibels(1) - heightInDecibels(3), SIX_DECIBELS, { abs: 1 });
    assert.ok(heightInDecibels(5) > 200, `${heightInDecibels(5)}`);
    assert.ok(heightInDecibels(4) < 100, `${heightInDecibels(4)}`);

    // in % of the first one, without it
    await chooseScale(bb3, 1);
    image = await stableDisplayImage(push);
    const color = image.pixel(harmonicX(3, LAST), CHART_BOTTOM - 20);
    const background = image.pixel(harmonicX(4, LAST), CHART_BOTTOM - 20);
    assert.notEqual(color, background);
    const height = number => countInColumn(image, harmonicX(number, LAST), color);
    assert.ok(height(3) > 200, `${height(3)}`);
    assertNear(height(5) / height(3), 0.5, { abs: 0.02 });
    for (const number of [2, 4, 6, 7, 8]) {
        assert.ok(height(number) <= 2, `H${number} ${height(number)}`);
    }

    // a tap selects a harmonic, the encoder the next one
    await touch(bb3, [harmonicX(5, LAST), 300]);
    image = await stableDisplayImage(push);
    assert.equal(height(5), 0);
    assert.ok(height(3) > 200);
    await bb3.write("SIMU:ENC -1");
    await sleep(500);
    await bb3.write("SIMU:ENC -1");
    await sleep(500);
    image = await stableDisplayImage(push);
    assert.equal(height(3), 0);
    assert.ok(height(5) > 100);

    // no peak near the frequency given: no harmonics
    await touch(bb3, setting(FUNDAMENTAL));
    await touch(bb3, choice(4));
    await waitForPage(bb3, page => page === PAGE.NUMERIC_KEYPAD, "the keypad");
    for (const key of ["3", "3", "0"]) {
        await touch(bb3, KEYPAD[key]);
    }
    await touch(bb3, KEYPAD_OK);
    await waitForPage(bb3, isAnalysis, "the analysis page");
    await checkSetting(bb3, "fundamental", 330);
    image = await stableDisplayImage(push);
    assert.equal(height(3) + height(5), 0);
    await touch(bb3, choice(0));
    await checkSetting(bb3, "fundamental", 0);
    image = await stableDisplayImage(push);
    assert.ok(height(3) > 200);
    await touch(bb3, CHOICES_BACK);

    // the other settings: the IEC method has two more
    await choose(bb3, THD, 1);
    await checkSetting(bb3, "thdOfTotal", true);
    await choose(bb3, METHOD, 2);
    await checkSetting(bb3, "method", 2);
    image = await stableDisplayImage(push);
    assertNear(height(5) / height(3), 0.5, { abs: 0.02 });
    await choose(bb3, 2, 0);
    await checkSetting(bb3, "iecValue", 2);
    await choose(bb3, METHOD, 0);
    await checkSetting(bb3, "method", 1);
    await choose(bb3, UP_TO, 0);
    await checkSetting(bb3, "harmonics", 10);
    await chooseScale(bb3, 0);

    // the peaks of the spectrum, opened up to half the sample rate; a tap on the label of the
    // cursor, which is on H3, removes it
    await touch(bb3, SPECTRUM);
    const frequencyX = frequency => Math.round(frequency / 475 * CHART_WIDTH);
    // beside the text of the label
    const label = [frequencyX(3 * FREQUENCY) - 40, 410];
    image = await stableDisplayImage(push);
    const labelColor = image.pixel(...label);
    await touch(bb3, label);
    image = await stableDisplayImage(push);
    assert.notEqual(image.pixel(...label), labelColor);
    for (const [number, isThere] of [[1, true], [2, false], [3, true], [4, false], [5, true], [6, false]]) {
        const runs = runsInRow(image, 200).filter(run => Math.abs((run.from + run.to) / 2 - frequencyX(number * FREQUENCY)) <= 6);
        assert.equal(runs.length > 0, isThere, `H${number}`);
    }

    // the signal: the newest four periods; twice as close two of them
    await choose(bb3, TRACE, 0);
    await touch(bb3, SIGNAL);
    image = await stableDisplayImage(push);
    // how many times it goes through the middle
    const crossings = () => runsInRow(image, 230, 6).length;
    assertNear(crossings(), 8, { abs: 1 });
    await touch(bb3, ZOOM_IN);
    image = await stableDisplayImage(push);
    assertNear(crossings(), 4, { abs: 1 });
    await touch(bb3, ZOOM_OUT);
    await touch(bb3, ZOOM_OUT);
    image = await stableDisplayImage(push);
    assertNear(crossings(), 16, { abs: 1 });

    // the drawer and the view are saved
    await touch(bb3, DRAWER);
    await checkSetting(bb3, "drawerIsOpen", false);
    await checkSetting(bb3, "view", VIEW_SIGNAL);
    push.close();
    await touch(bb3, BACK);
    await waitForPage(bb3, isHistory, "the history page");
    assert.deepEqual(await bb3.errors(), []);
});

test("analysis page: two fingers zoom the signal and the spectrum", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    await openWaveform(bb3);
    await openAnalysisOfFile(bb3);
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    await push.command("SUBS:DISP 30");

    await touch(bb3, SETUP);
    await choose(bb3, TRACE, 1);
    // the spectrum: H3 is between the fingers and stays there, H1 and H5 go away from it
    await touch(bb3, SPECTRUM);
    let image = await stableDisplayImage(push);
    const peaks = () => runsInRow(image, 200, 6).map(run => (run.from + run.to) / 2);
    const [h1, h3, h5] = peaks();
    assert.ok(h5, `${peaks()}`);
    const zoom = await pinch(bb3, [[h3 - 50, 200], [h3 + 50, 200]], [[h3 - 100, 200], [h3 + 100, 200]].map(point => point.map(Math.round)));
    image = await stableDisplayImage(push);
    const near = peaks();
    const h3Near = near.find(x => Math.abs(x - h3) <= 8);
    assert.ok(h3Near, `${near}, H3 was at ${h3}`);
    const h5Near = near.find(x => x > h3Near + 20);
    const scale = h5Near ? (h5Near - h3Near) / (h5 - h3) : zoom.least;
    assert.ok(scale >= zoom.least * 0.95 && scale <= zoom.most * 1.05, `${near}, before ${[h1, h3, h5]}, ${JSON.stringify(zoom)}`);

    // the signal: four periods, how many times it goes through the middle
    await choose(bb3, TRACE, 0);
    await touch(bb3, SIGNAL);
    const crossings = async () => runsInRow(await stableDisplayImage(push), 230, 6).length;
    assertNear(await crossings(), 8, { abs: 1 });
    await pinch(bb3, [[210, 200], [310, 200]], [[160, 200], [376, 200]]);
    assertNear(await crossings(), 4, { abs: 1 });
    await pinch(bb3, [[60, 200], [460, 200]], [[210, 200], [308, 200]]);
    assertNear(await crossings(), 16, { abs: 2 });
    push.close();
    assert.deepEqual(await bb3.errors(), []);
});

test("analysis page: the menu, the samples and the spectrum are saved as DLOG files", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const openMenu = async () => {
        await touch(bb3, MENU);
        await waitForPage(bb3, page => page === PAGE.ANALYSIS_MENU, "the menu");
    };
    // the path in the storage and what is in the file
    const save = async item => {
        await openMenu();
        await touch(bb3, item);
        const message = await waitForToast(bb3, "Saved as");
        const name = message.match(/\/Recordings\/(.*\.dlog)/)[1];
        return { name, file: path.join(bb3.sim.stateDir, "storage", "Recordings", name) };
    };
    await waitForGui(bb3);
    await openWaveform(bb3);
    await openAnalysisOfFile(bb3);

    // there is no average without Live
    await openMenu();
    await touch(bb3, RESTART_AVERAGE);
    assert.equal(await activePage(bb3), PAGE.ANALYSIS_MENU);
    // the choices are open, in the drawer
    await touch(bb3, CHOOSE_TRACE);
    await waitForPage(bb3, isAnalysis, "the analysis page");
    await checkSetting(bb3, "drawerTab", 1);
    await touch(bb3, choice(1));
    await sleep(1000);

    const { rows, columns, period, startTime } = readRecording(path.join(bb3.sim.stateDir, "storage", "Recordings", "wave.dlog"));
    const first = await save(SAVE_SAMPLES);
    const saved = readRecording(first.file);
    assert.deepEqual(saved.rows, rows.map(row => ({ valid: row.valid, values: [row.values[1]] })));
    assert.equal(saved.columns.length, 1);
    for (const name of ["label", "unit", "slot", "channel", "color"]) {
        assert.equal(saved.columns[0][name], columns[1][name], name);
    }
    assert.deepEqual([saved.period, saved.startTime, saved.comment, saved.rowType], [period, startTime, "Analysis", ROW_TYPE_INTERVAL]);
    assertNear(saved.duration, WAVEFORM.numRows * WAVEFORM.period, { abs: 1e-3 });
    const content = fs.readFileSync(first.file);

    // Open; the file that is analysed is not replaced by its samples
    await touch(bb3, TOAST_BUTTON);
    await waitForPage(bb3, isHistory, "the file");
    await waitForNoToast(bb3);
    await openAnalysisOfFile(bb3);
    await sleep(1000);
    const second = await save(SAVE_SAMPLES);
    assert.equal(second.name, first.name.replace(".dlog", " (2).dlog"));
    // (how it is shown is after its rows)
    assert.ok(fs.readFileSync(first.file).subarray(0, content.length).equals(content));
    assert.deepEqual(readRecording(second.file).rows, saved.rows);
    // a touch beside the toast closes it
    await touch(bb3, [260, 350]);
    await waitForNoToast(bb3);

    // the spectrum: a row for each frequency; the peaks of H1, H3 and H5
    const spectrumFile = await save(SAVE_SPECTRUM);
    assert.match(spectrumFile.name, / spectrum /);
    const spectrum = readRecording(spectrumFile.file);
    assert.deepEqual([spectrum.columns.length, spectrum.columns[0].unit, spectrum.xUnit, spectrum.comment, spectrum.rowType, spectrum.yScaleType],
        [1, columns[1].unit, UNIT_HERTZ, "Spectrum", ROW_TYPE_POINT, SCALE_TYPE_LOGARITHMIC]);
    assertNear((spectrum.rows.length - 1) * spectrum.period, 1 / WAVEFORM.period / 2, { abs: 2 * spectrum.period });
    const highestNear = frequency => Math.max(...spectrum.rows.filter((_, i) => Math.abs(i * spectrum.period - frequency) < 2).map(row => row.values[0]));
    assertNear(highestNear(3 * FREQUENCY) / highestNear(FREQUENCY), 0.5, { abs: 0.05 });
    assertNear(highestNear(5 * FREQUENCY) / highestNear(FREQUENCY), 0.25, { abs: 0.05 });
    assert.ok(highestNear(2 * FREQUENCY) < 0.001 * highestNear(FREQUENCY));
    await touch(bb3, TOAST_BUTTON);
    await waitForPage(bb3, isHistory, "the file of the spectrum");
    assert.deepEqual(await bb3.errors(), []);
});

test("analysis page: the limits of IEC 61000-3-2", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    await waitForGui(bb3);
    await openWaveform(bb3, MAINS_WAVEFORM);
    await openAnalysisOfFile(bb3);
    await touch(bb3, SETUP);
    await choose(bb3, TRACE, 1);
    await touch(bb3, HARMONICS);
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    await push.command("SUBS:DISP 30");

    const LAST = 40;
    const ZERO_LINE = 394;
    let image;
    const barColor = number => image.pixel(harmonicX(number, LAST), ZERO_LINE - 10);
    const height = number => countInColumn(image, harmonicX(number, LAST), barColor(number));
    // the line of 100 % between the bars, where it has a dash
    const LINE_FROM = harmonicX(20, LAST);
    const lineHeight = color => {
        for (let y = ZERO_LINE - 1; y >= CHART_TOP; y--) {
            if (Array.from({ length: 10 }, (_, i) => image.pixel(LINE_FROM + i, y)).includes(color)) {
                return ZERO_LINE - y;
            }
        }
    };

    // class A: all pass
    await choose(bb3, LIMITS, 1);
    await checkSetting(bb3, "limitClass", 1);
    image = await stableDisplayImage(push);
    const passColor = barColor(11);
    const background = barColor(12);
    assert.notEqual(passColor, background);
    for (const number of [3, 5, 7, 9]) {
        assert.equal(barColor(number), passColor, `H${number}`);
    }

    // class D needs the power
    await choose(bb3, LIMITS, 4);
    await checkSetting(bb3, "limitClass", 4);
    image = await stableDisplayImage(push);
    assert.notEqual(barColor(11), passColor);

    // the limits in A for 230 W: 3.4, 1.9, 1, 0.5 and 0.35 mA/W; only H11 is over its one
    await choose(bb3, VOLTAGE, 1);
    image = await stableDisplayImage(push);
    const failColor = barColor(11);
    assert.ok(failColor !== passColor && failColor !== background);
    const line = lineHeight(failColor);
    for (const [number, limit] of [[3, 0.782], [5, 0.437], [7, 0.23], [9, 0.115], [11, 0.0805]]) {
        assert.equal(barColor(number), number === 11 ? failColor : passColor, `H${number}`);
        assertNear(height(number) / line, MAINS_WAVEFORM.harmonics[number] / limit, { abs: 0.03 });
    }

    // the power isn't there without the voltage
    await choose(bb3, VOLTAGE, 0);
    image = await stableDisplayImage(push);
    assert.notEqual(barColor(11), failColor);
    // a voltage has no limits
    await choose(bb3, LIMITS, 1);
    await choose(bb3, TRACE, 0);
    image = await stableDisplayImage(push);
    assert.equal(lineHeight(failColor), undefined);
    push.close();
    assert.deepEqual(await bb3.errors(), []);
});

test("analysis page: the samples of the history, or none", {
    slots: { 1: "dcp405plus" }, simOnly: true, env: { DCP405PLUS_TEST_SINE_HZ: "50" },
    beforeStart: stateDir => fs.appendFileSync(
        path.join(stateDir, "storage", "config.txt"),
        "[history_view]\n\ttimePerDivision=0.5\n\tdrawerIsOpen=1\n\tdrawerTab=2\n[analysis]\n\tview=1\n"
    )
}, async bb3 => {
    await waitForGui(bb3);
    await sleep(2000);
    const source = (await bb3.query("SENS:HIST:CAT?")).match(/"(DCP405[^"]*)"/)[1];
    await bb3.write(`SENS:HIST:RULE "${source}","fast","u.mon","",0.001,0,0,0,0`);
    for (const command of ["INST:SEL CH1", "VOLT 5", "CURR 1", "OUTP ON,(@101)"]) {
        await bb3.write(command);
    }
    await sleep(6000);
    await openHistory(bb3);
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    await push.command("SUBS:DISP 30");

    // the first trace is U: 50 Hz of 500 Hz, or of 475 Hz (H9.5) if the frequency found is a
    // bit more than 50 Hz
    await touch(bb3, HISTORY_MENU);
    await waitForPage(bb3, page => page === PAGE.HISTORY_MENU, "the menu");
    await touch(bb3, HISTORY_ANALYSIS);
    await waitForPage(bb3, isAnalysis, "the analysis page");
    let image = await stableDisplayImage(push);
    const peakX = 53;
    // the middle of the sides of the peak; at 0 Hz there is the rest of the DC
    const getPeakX = () => {
        const runs = runsInRow(image, 200).filter(run => run.from > 20);
        return (runs[0].from + runs.at(-1).to) / 2;
    };
    assertNear(getPeakX(), peakX, { abs: 4 });
    // it goes with a drag of the chart that is zoomed in
    await touch(bb3, ZOOM_IN);
    await drag(bb3, [100, 200], [400, 200], 1500);
    image = await stableDisplayImage(push);
    assertNear(getPeakX(), 2 * peakX, { abs: 6 });
    await touch(bb3, BACK);
    await waitForPage(bb3, isHistory, "the history page");

    // nothing is recorded of I: the page says so, without a chart
    await bb3.write(`SENS:HIST:RULE:DEL "${source}","output"`);
    await sleep(2500);
    // the time after the change, between two cursors
    await touch(bb3, [400, 200]);
    await touch(bb3, [480, 200]);
    // (the list is still for the first pixels of the drag, and it stops at a row)
    const scrolledRows = 4;
    await drag(bb3, measureRow(scrolledRows + 1), measureRow(0), 1500);
    await sleep(500);
    await touch(bb3, measureRow(SECOND_TRACE_ROW - scrolledRows));
    await waitForPage(bb3, isAnalysis, "the analysis page");
    image = await stableDisplayImage(push);
    // the message and the button Live are in the middle, there are no grid lines
    const background = image.pixel(10, 100);
    const isEmptyRow = y => Array.from({ length: CHART_WIDTH - 1 }, (_, x) => x).every(x => image.pixel(x, y) === background);
    assert.ok(isEmptyRow(100) && isEmptyRow(350));
    assert.ok(!Array.from({ length: 30 }, (_, i) => 175 + i).every(isEmptyRow), "the message");
    assert.notEqual(image.pixel(200, 248), background, "the button");
    push.close();
    assert.deepEqual(await bb3.errors(), []);
});
