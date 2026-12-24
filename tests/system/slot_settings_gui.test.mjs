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

// The settings page of a slot without a working module (PAGE.SLOT_SETTINGS):
// its switch Enabled is the same as SYSTem:SLOT:STATe. A working module that
// is enabled again shows its own settings page in the place of this one.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { configValue, test } from "../lib/bb3test.mjs";
import { METADATA_VERSION, makeLibraryIncompatible } from "../lib/firmware.mjs";
import { PAGE, drag, isModulePage, showAllOnMainPage, touch, waitForGui, waitForNoToast, waitForPage, waitForToast } from "../lib/gui.mjs";

// display coordinates: the switch, the view of slot 1 in 3 columns
const ENABLED_SWITCH = [735, 137];
const SLOT_1 = [130, 400];

async function waitForState(bb3, slot, expected) {
    for (let i = 0; (await bb3.queryInt(`SYST:SLOT:STAT? ${slot}`)) !== expected; i++) {
        assert.ok(i < 100, `slot ${slot}: the state is not ${expected}`);
        await sleep(50);
    }
}

async function openSlot1Settings(bb3) {
    await waitForPage(bb3, p => p === PAGE.MAIN, "the main page");
    await drag(bb3, SLOT_1, [SLOT_1[0], SLOT_1[1] - 300]);
    await waitForPage(bb3, p => p === PAGE.SLOT_SETTINGS, "the slot settings page");
}

test(
    "the slot of a module that needs a firmware update is disabled and enabled with the switch",
    {
        slots: { 1: "demo-psu", 2: "dcp405plus" }, simOnly: true, beforeStart: showAllOnMainPage(),
        changeSimulator: dir => makeLibraryIncompatible(dir, "demo-psu", { metadataVersion: METADATA_VERSION - 1 })
    },
    async bb3 => {
        await waitForGui(bb3);
        // the first touch only closes the message
        assert.equal(await waitForToast(bb3, "the firmware update"), "A module needs a firmware update");
        await touch(bb3, SLOT_1);
        await waitForNoToast(bb3);
        await openSlot1Settings(bb3);

        await touch(bb3, ENABLED_SWITCH);
        await waitForState(bb3, 1, 0);
        assert.equal(await configValue(bb3, "slot1", "enabled", "0"), "0");
        assert.equal(await bb3.queryInt("SYST:SLOT:STAT? 2"), 1);

        await touch(bb3, ENABLED_SWITCH);
        await waitForState(bb3, 1, 1);
        assert.equal(await configValue(bb3, "slot1", "enabled", "1"), "1");
        assert.deepEqual(await bb3.errors(), []);
    }
);

test(
    "a working module that was disabled is enabled with the switch, its settings page is shown",
    { slots: { 1: "dcp405plus" }, simOnly: true, beforeStart: showAllOnMainPage() },
    async bb3 => {
        await waitForGui(bb3);
        await bb3.write("SYST:SLOT:STAT 1,OFF");
        await waitForState(bb3, 1, 0);
        await bb3.expectError("INST:SEL CH1", -240);
        await openSlot1Settings(bb3);

        await touch(bb3, ENABLED_SWITCH);
        await waitForState(bb3, 1, 1);
        await waitForPage(bb3, isModulePage, "the settings page of the module");
        await bb3.write("INST:SEL CH1");
        await bb3.write("VOLT 2.5");
        assert.equal(await bb3.queryFloat("VOLT?"), 2.5);
        assert.deepEqual(await bb3.errors(), []);
    }
);
