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

// Changes the user makes outside of the SCPI parser (ScpiClient::userCommand
// in src/bb3/module/module-scpi-client.h) follow the rules of coupling and
// tracking as over SCPI: the list editor's exit condition and the user switch
// with the action "Output Enable", driven by touches (SIMUlator:TOUCH).

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { MENU_MODULE_SETTINGS, USER_SWITCH_4, openMainMenu, touch, touchWindow, waitForGui } from "../lib/gui.mjs";

const slots = { 1: "dcp405plus", 2: "dcp405plus" };
const options = { slots, simOnly: true };

// the user switch action "Output Enable" (persist_conf::USER_SWITCH_ACTION_OUTPUT_ENABLE)
const userSwitchOptions = {
    slots,
    simOnly: true,
    beforeStart: stateDir => fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[user_switch]\n\taction=4\n")
};

// display coordinates
const SLOT_SETTINGS_LIST_PROGRAM = [690, 80];
const LIST_EDITOR_ON_LIST_STOP = [680, 380]; // a touch selects the next value

async function channelQuery(bb3, channel, query) {
    await bb3.write(`INST:SEL CH${channel}`);
    return bb3.query(query);
}

// the list editor of the power channel of the slot, the trigger modes must be LIST
async function openListEditor(bb3, slot) {
    await openMainMenu(bb3);
    await touch(bb3, MENU_MODULE_SETTINGS[slot]);
    await touch(bb3, SLOT_SETTINGS_LIST_PROGRAM);
}

test("list editor, tracking: the exit condition goes to the tracked channels", options, async bb3 => {
    await bb3.write("OUTP:TRAC (@101,201)");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:MODE LIST");
    await bb3.write("CURR:MODE LIST");
    await openListEditor(bb3, 1);

    await touch(bb3, LIST_EDITOR_ON_LIST_STOP);

    assert.equal(await channelQuery(bb3, 1, "TRIG:EXIT:COND?"), "FIRS");
    assert.equal(await channelQuery(bb3, 2, "TRIG:EXIT:COND?"), "FIRS");
    assert.deepEqual(await bb3.errors(), []);
});

test("list editor, series: the follower's exit condition can't be changed", options, async bb3 => {
    await bb3.write("INST:COUP:TRAC SER");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:MODE LIST");
    await bb3.write("CURR:MODE LIST");
    await sleep(200);
    await openListEditor(bb3, 2);

    await touch(bb3, LIST_EDITOR_ON_LIST_STOP);

    assert.equal(await channelQuery(bb3, 1, "TRIG:EXIT:COND?"), "OFF");
    assert.equal(await channelQuery(bb3, 2, "TRIG:EXIT:COND?"), "OFF");
    assert.deepEqual(await bb3.errors(), []);
});

test("user switch output enable, series: the leader switches the pair", userSwitchOptions, async bb3 => {
    await bb3.write("INST:COUP:TRAC SER");
    await waitForGui(bb3);

    await touchWindow(bb3, USER_SWITCH_4);
    assert.equal(await bb3.query("OUTP? (@101,201)"), "1,1");

    await touchWindow(bb3, USER_SWITCH_4);
    assert.equal(await bb3.query("OUTP? (@101,201)"), "0,0");
    assert.deepEqual(await bb3.errors(), []);
});

test("user switch output enable, tracking: all the tracked channels", userSwitchOptions, async bb3 => {
    await bb3.write("OUTP:TRAC (@101,201)");
    await waitForGui(bb3);

    await touchWindow(bb3, USER_SWITCH_4);
    assert.equal(await bb3.query("OUTP? (@101,201)"), "1,1");

    await touchWindow(bb3, USER_SWITCH_4);
    assert.equal(await bb3.query("OUTP? (@101,201)"), "0,0");
    assert.deepEqual(await bb3.errors(), []);
});
