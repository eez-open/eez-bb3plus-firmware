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

// Every slot view layout has its own display mode: DISPlay:VIEW and the
// display mode tiles of the slot_view_configuration page set the mode of the
// present layout, the device settings keep one mode per layout. The modes are
// 1 numeric, 2 bar, 3 YT scroll, 4 YT scan.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { test } from "../lib/bb3test.mjs";
import { PAGE, USER_SWITCH_2, touch, touchWindow, waitForGui, waitForPage } from "../lib/gui.mjs";

// display coordinates: the tiles of the slot_view_configuration page
const LAYOUT_3_COLUMNS = [124, 146];
const LAYOUT_FULL_SIZE = [676, 146];
const DISPLAY_MODE_BAR = [314, 286];

// the front panel button, from the main page after the start of the GUI
async function openSlotViewConfiguration(bb3) {
    await waitForGui(bb3);
    await touchWindow(bb3, USER_SWITCH_2);
    await waitForPage(bb3, page => page === PAGE.SLOT_VIEW_CONFIGURATION, "the slot view configuration");
}

async function view(bb3) {
    return parseInt(await bb3.query("DISP:VIEW?"));
}

// the [slot_view] properties of the saved configuration
function slotViewConfig(stateDir) {
    const text = fs.readFileSync(path.join(stateDir, "storage", "config.txt"), "utf8");
    const result = {};
    let group = "";
    for (const line of text.split("\n")) {
        const groupMatch = line.match(/^\[(\w+)\]/);
        if (groupMatch) {
            group = groupMatch[1];
        } else if (group === "slot_view") {
            const property = line.trim().match(/^(\w+)=(.*)$/);
            if (property) {
                result[property[1]] = property[2];
            }
        }
    }
    return result;
}

test("slot view: a display mode per layout", { simOnly: true }, async bb3 => {
    // 3 Columns, numeric
    assert.equal(await view(bb3), 1);
    await bb3.write("DISP:VIEW 3");
    assert.equal(await view(bb3), 3);

    for (const mode of [0, 5]) {
        await assert.rejects(bb3.write(`DISP:VIEW ${mode}`), { code: -224 });
    }
    assert.deepEqual((await bb3.errors()).map(([code]) => code), [-224, -224]);
    assert.equal(await view(bb3), 3);

    // Full Size has its own mode, numeric until the Bar tile is chosen
    await openSlotViewConfiguration(bb3);
    await touch(bb3, LAYOUT_FULL_SIZE);
    assert.equal(await view(bb3), 1);
    await openSlotViewConfiguration(bb3);
    await touch(bb3, DISPLAY_MODE_BAR);
    assert.equal(await view(bb3), 2);

    // back to 3 Columns: YT scroll again
    await openSlotViewConfiguration(bb3);
    await touch(bb3, LAYOUT_3_COLUMNS);
    assert.equal(await view(bb3), 3);

    let config = {};
    for (let i = 0; i < 20; i++) {
        config = slotViewConfig(bb3.sim.stateDir);
        if (config.displayModeFullSize === "1" && config.layout === "0") {
            break;
        }
        await sleep(250);
    }
    assert.equal(config.layout, "0");
    assert.equal(config.displayMode3Columns, "2");
    assert.equal(config.displayMode2Columns, "0");
    assert.equal(config.displayMode3Rows, "0");
    assert.equal(config.displayMode2Rows, "0");
    assert.equal(config.displayModeFullSize, "1");
    assert.equal(config.displayMode, undefined);

    assert.deepEqual(await bb3.errors(), []);
});
