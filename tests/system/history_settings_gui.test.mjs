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

// The history settings (src/bb3/history/history_settings_gui.cpp): the limits of
// the disk, the protected time ranges, the rules of the modules and deleting the
// history of a module. What the pages do is read over SENSe:HISTory.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { INTERNAL_PAGE, MENU_SETTINGS, PAGE, SETTINGS_HISTORY, VIEW_HISTORY, activePage, drag, enterOnKeypad, openMainMenu, touch, waitForPage, waitForToast } from "../lib/gui.mjs";
import { PushClient, stableDisplayImage } from "../lib/push.mjs";

// display coordinates: the bar
const BACK = [32, 452];
const SET = [697, 452];
// the history settings
const LARGEST_SIZE = [300, 70];
const ALWAYS_FREE = [300, 135];
const PROTECTED = [300, 200];
const FIRST_MODULE = [300, 310];
// at the end of the page
const LAST_MODULE = [300, 275];
const RESTORE_SETTINGS = [400, 379];
// the menu of a protected range
const SHOW_RANGE = [400, 236];
const REMOVE_PROTECTION = [400, 300];
// the page of a module with one rule
const moduleRow = i => [300, 70 + 65 * i];
const ADD_RULE = 1;
const RESTORE_RULES = 2;
// the page of a rule
const SAMPLE_PERIOD = [677, 135];
const PERIOD_2_MS = [430, 246];
// a row of a page with fields
const fieldRow = i => [300, 28 + 56 * i];
const YES = [576, 306];

async function openHistorySettings(bb3) {
    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await touch(bb3, SETTINGS_HISTORY);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_HISTORY, "the history settings");
}

async function openModule(bb3, position = FIRST_MODULE) {
    await openHistorySettings(bb3);
    await touch(bb3, position);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_HISTORY_MODULE, "the page of the module");
}

// Moves the content of the page up by the pixels (down: negative), or to its end.
// Slow: after a flick a touch only stops the scrolling.
async function scroll(bb3, pixels) {
    const DRAG_THRESHOLD = 32;
    const distance = pixels + Math.sign(pixels) * DRAG_THRESHOLD;
    const from = pixels > 0 ? 400 : 30;
    await drag(bb3, [300, from], [300, from - distance], Math.abs(distance) * 6);
}
const TO_END = 330;

async function answerYes(bb3) {
    await waitForPage(bb3, page => page === PAGE.ARE_YOU_SURE_WITH_MESSAGE, "the question");
    await touch(bb3, YES);
}

async function getSource(bb3, prefix) {
    const source = (await bb3.query("SENS:HIST:CAT?")).match(new RegExp(`"(${prefix}[^"]*)"`));
    assert.ok(source, `the source ${prefix}`);
    return source[1];
}

// { name: [fields, condition, period, before, after, keep, maximum size] }
async function getRules(bb3, source) {
    const values = JSON.parse(`[${await bb3.query(`SENS:HIST:RULE? "${source}"`)}]`);
    const rules = {};
    for (let i = 1; i < values.length; i += 8) {
        rules[values[i]] = values.slice(i + 1, i + 8);
    }
    return rules;
}

async function waitFor(get, expected, what) {
    for (const end = Date.now() + 10000; ; ) {
        const value = await get();
        if (JSON.stringify(value) === JSON.stringify(expected)) {
            return;
        }
        if (Date.now() >= end) {
            assert.deepEqual(value, expected, what);
        }
        await sleep(100);
    }
}

const DEFAULT_RULE = ["u.mon,i.mon,p.mon", "output_enable = 1", 0.001, 3, 3, 86400, 0];

test("history settings: View History, Back is the settings again", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    await openHistorySettings(bb3);
    for (let i = 0; i < 2; i++) {
        await touch(bb3, VIEW_HISTORY);
        await waitForPage(bb3, page => page === PAGE.HISTORY, "the history");
        await touch(bb3, BACK);
        await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_HISTORY, "the history settings again");
    }
    await touch(bb3, BACK);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS, "the settings");
    assert.deepEqual(await bb3.errors(), []);
});

test("history settings: the limits of the disk", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const limits = async () => (await bb3.query("SENS:HIST:LIM?")).split(",").slice(0, 2).map(Number);
    assert.deepEqual(await limits(), [20, 10]);
    await openHistorySettings(bb3);
    // it has the focus, so the first touch opens the keypad
    await touch(bb3, LARGEST_SIZE);
    await enterOnKeypad(bb3, "35");
    await waitFor(limits, [35, 10], "the largest size");
    await touch(bb3, ALWAYS_FREE);
    await touch(bb3, ALWAYS_FREE);
    await enterOnKeypad(bb3, "5");
    await waitFor(limits, [35, 5], "the free space");
});

test("history settings: a rule is changed, added and deleted, the default rules", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, "DCP405");
    const rules = () => getRules(bb3, source);
    assert.deepEqual(await rules(), { output: DEFAULT_RULE });

    // changed, not stored before the check mark
    await openModule(bb3);
    await touch(bb3, moduleRow(0));
    await touch(bb3, SAMPLE_PERIOD);
    await waitForPage(bb3, page => page === INTERNAL_PAGE.SELECT_FROM_ENUM, "the sample periods");
    await touch(bb3, PERIOD_2_MS);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_HISTORY_RULE, "the page of the rule");
    assert.deepEqual(await rules(), { output: DEFAULT_RULE });
    await touch(bb3, SET);
    const changed = [...DEFAULT_RULE];
    changed[2] = 0.002;
    await waitFor(rules, { output: changed }, "the changed rule");
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_HISTORY_MODULE, "the page of the module");

    // a rule without fields can't be stored; here the condition is the first change
    await touch(bb3, moduleRow(ADD_RULE));
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_HISTORY_RULE, "the page of the new rule");
    await scroll(bb3, 240);
    await touch(bb3, [400, 274]);
    await waitForPage(bb3, page => page === PAGE.HISTORY_CONDITION_FIELDS, "the fields of a condition");
    await touch(bb3, fieldRow(1));
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_HISTORY_RULE, "the page of the new rule");
    await touch(bb3, SET);
    assert.match(await waitForToast(bb3, "a rule without fields"), /fields/);
    await touch(bb3, [399, 160]);

    // "I > 2 A until 1 A"
    await touch(bb3, [430, 208]);
    await enterOnKeypad(bb3, "2");
    await touch(bb3, [636, 208]);
    await touch(bb3, [636, 208]);
    await enterOnKeypad(bb3, "1");
    // the fields: chosen in the other order than the module has them
    await scroll(bb3, -240);
    await touch(bb3, moduleRow(1));
    await waitForPage(bb3, page => page === PAGE.HISTORY_RULE_FIELDS, "the fields of the rule");
    await touch(bb3, fieldRow(2));
    await touch(bb3, fieldRow(1));
    await touch(bb3, fieldRow(0));
    await touch(bb3, fieldRow(0));
    await touch(bb3, BACK);
    await touch(bb3, SET);
    const added = ["i.mon,p.mon", "i.mon > 2 OFF 1", 0.01, 5, 5, 604800, 0];
    await waitFor(rules, { output: changed, rule1: added }, "the new rule");

    // deleted: its last row
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_HISTORY_MODULE, "the page of the module");
    await touch(bb3, moduleRow(1));
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_HISTORY_RULE, "the page of the rule");
    await scroll(bb3, TO_END);
    await touch(bb3, [400, 380]);
    await answerYes(bb3);
    await waitFor(rules, { output: changed }, "the rule is deleted");

    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_HISTORY_MODULE, "the page of the module");
    await touch(bb3, moduleRow(RESTORE_RULES));
    await answerYes(bb3);
    await waitFor(rules, { output: DEFAULT_RULE }, "the default rules");
});

// The row of a rule tells how much space it needs, the title above the rules the space of all of them.
test("history settings: the space in total only of more than one rule", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const source = await getSource(bb3, "DCP405");
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        assert.deepEqual(await push.command("SUBS:DISP 20"), []);
        // the title has a text at the right
        const hasTotal = async () => {
            const image = await stableDisplayImage(push);
            const background = image.pixel(780, 16);
            return Array.from({ length: 200 * 20 }, (_, i) => image.pixel(570 + i % 200, 18 + Math.floor(i / 200))).some(color => color !== background);
        };
        await openModule(bb3);
        await waitFor(hasTotal, false, "no total of one rule");
        await bb3.write(`SENS:HIST:RULE "${source}","slow","u.mon","",1,0,0,86400,0`);
        await waitFor(hasTotal, true, "the total of two rules");
    } finally {
        push.close();
    }
});

test("history settings: the default settings", { slots: { 1: "dcp405plus", 2: "mio168plus" }, simOnly: true }, async bb3 => {
    const limits = async () => (await bb3.query("SENS:HIST:LIM?")).split(",").slice(0, 2).map(Number);
    const psu = await getSource(bb3, "DCP405");
    const mio = await getSource(bb3, "MIO168");
    const rules = async () => [await getRules(bb3, psu), await getRules(bb3, mio)];
    const defaultRules = await rules();
    assert.deepEqual(defaultRules[0], { output: DEFAULT_RULE });

    const time = Math.floor(parseFloat(await bb3.query("SENS:HIST:TIME?")));
    await bb3.write(`SENS:HIST:PROT ${time - 60},${time - 10},"kept"`);
    await bb3.write("SENS:HIST:LIM 35,5");
    await bb3.write(`SENS:HIST:RULE:DEL "${psu}","output"`);
    await bb3.write(`SENS:HIST:RULE "${psu}","mine","u.mon","",0.1,0,0,0,0`);
    await bb3.write(`SENS:HIST:RULE "${mio}","mine","ain[0].value","",0.1,0,0,0,0`);
    assert.deepEqual(await limits(), [35, 5]);
    assert.deepEqual((await rules()).map(Object.keys), [["mine"], [...Object.keys(defaultRules[1]), "mine"]]);

    await openHistorySettings(bb3);
    await scroll(bb3, TO_END);
    await touch(bb3, RESTORE_SETTINGS);
    await answerYes(bb3);
    await waitFor(limits, [20, 10], "the default limits");
    await waitFor(rules, defaultRules, "the default rules");
    // what isn't a setting stays
    assert.match(await bb3.query("SENS:HIST:PROT?"), /^1,.*"kept"/);
    assert.equal(await activePage(bb3), PAGE.SYS_SETTINGS_HISTORY);
    assert.deepEqual(await bb3.errors(), []);
});

test("history settings: a protected range is shown and its protection removed", { slots: { 1: "dcp405plus" }, simOnly: true }, async bb3 => {
    const time = Math.floor(parseFloat(await bb3.query("SENS:HIST:TIME?")));
    const count = async () => parseInt((await bb3.query("SENS:HIST:PROT?")).split(",")[0]);
    await bb3.write(`SENS:HIST:PROT ${time - 600},${time - 300},"older"`);
    await bb3.write(`SENS:HIST:PROT ${time - 60},${time - 10},"newer"`);

    const openRange = async () => {
        await openHistorySettings(bb3);
        await touch(bb3, PROTECTED);
        await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_HISTORY_PROTECTED, "the protected ranges");
        await touch(bb3, [300, 38]);
        await waitForPage(bb3, page => page === PAGE.HISTORY_PROTECTED_RANGE_MENU, "the menu of the range");
    };
    // the newest is the first one
    await openRange();
    await touch(bb3, REMOVE_PROTECTION);
    await waitFor(count, 1, "the protection is removed");
    assert.match(await bb3.query("SENS:HIST:PROT?"), /"older"/);

    await touch(bb3, [300, 38]);
    await waitForPage(bb3, page => page === PAGE.HISTORY_PROTECTED_RANGE_MENU, "the menu of the range");
    await touch(bb3, SHOW_RANGE);
    await waitForPage(bb3, page => page === PAGE.HISTORY, "the history page");
    // the cursors are at its ends: what is protected between them is the same time
    await bb3.write(`SENS:HIST:PROT:DEL ${time - 600},${time - 300}`);
    await touch(bb3, [712, 452]);
    await waitForPage(bb3, page => page === PAGE.HISTORY_MENU, "the menu");
    await touch(bb3, [626, 324]);
    await waitFor(count, 1, "the protected range");
    const [, from, to] = (await bb3.query("SENS:HIST:PROT?")).split(",").map(Number);
    assert.ok(Math.abs(from - (time - 600)) < 1 && Math.abs(to - (time - 300)) < 1, `${from - time}, ${to - time}`);
});

test("history settings: deleting the history of a module", { slots: { 1: "dcp405plus", 2: "mio168plus" }, simOnly: true }, async bb3 => {
    const sim = bb3.sim;
    const source = await getSource(bb3, "DCP405");
    const hasData = async scpi => {
        const time = parseFloat(await scpi.query("SENS:HIST:TIME?"));
        return parseInt((await scpi.query(`SENS:HIST:DATA? "${source}","u.mon",${time - 20},${time - 3},17`)).split(",")[0]) > 0;
    };
    const rule = ["u.mon", "", 0.1, 0, 0, 86400, 0];
    await bb3.write(`SENS:HIST:RULE "${source}","output","u.mon","",0.1,0,0,86400,0`);
    await sleep(5000);
    assert.ok(await hasData(bb3));

    // not while a part of it is protected
    const time = Math.floor(parseFloat(await bb3.query("SENS:HIST:TIME?")));
    await bb3.write(`SENS:HIST:PROT ${time - 60},${time},""`);
    await openModule(bb3);
    await scroll(bb3, TO_END);
    const DELETE_HISTORY = [400, 380];
    await touch(bb3, DELETE_HISTORY);
    await answerYes(bb3);
    assert.match(await waitForToast(bb3, "a part is protected"), /protected/);
    await touch(bb3, [399, 160]);
    assert.ok(await hasData(bb3));
    await bb3.write(`SENS:HIST:PROT:DEL ${time - 60},${time}`);

    await touch(bb3, DELETE_HISTORY);
    await answerYes(bb3);
    await waitForToast(bb3, "deleted");
    assert.equal(await hasData(bb3), false);
    // the installed module stays, with its rules
    assert.deepEqual(await getRules(bb3, source), { output: rule });

    // without the module: it is the last one, its rule can only be deleted
    await sleep(3000);
    await sim.stop(bb3);
    bb3.close();
    sim.slots = { 2: "mio168plus" };
    sim._writeState();
    const again = await sim.startAgain();
    try {
        await openHistorySettings(again);
        await scroll(again, TO_END);
        await touch(again, LAST_MODULE);
        await waitForPage(again, page => page === PAGE.SYS_SETTINGS_HISTORY_MODULE, "the page of the module");
        await touch(again, moduleRow(0));
        await waitForPage(again, page => page === PAGE.SYS_SETTINGS_HISTORY_RULE_INFO, "the rule");
        await scroll(again, TO_END);
        await touch(again, [400, 380]);
        await answerYes(again);
        await waitFor(() => getRules(again, source), {}, "the rule is deleted");
        await waitForPage(again, page => page === PAGE.SYS_SETTINGS_HISTORY_MODULE, "the page of the module");
        await touch(again, [400, 315]);
        await answerYes(again);
        await waitForPage(again, page => page === PAGE.SYS_SETTINGS_HISTORY, "the module is gone");
        assert.ok(!(await again.query("SENS:HIST:CAT?")).includes(source));
    } finally {
        await sim.stop(again);
        again.close();
    }
});
