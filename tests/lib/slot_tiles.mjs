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

// The tiles of the analog inputs and outputs in the slot views of the MIO168+
// and the BIO2210.

import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { INTERNAL_PAGE, KEYPAD_CANCEL, PAGE, activePage, inKeypadWithRanges, touch, waitForPage } from "./gui.mjs";

// a folder for the pictures of the pages, to look at them
const PICTURES = process.env.BB3_TEST_PICTURES;

export async function picture(bb3, name) {
    if (PICTURES) {
        fs.writeFileSync(path.join(PICTURES, `${name}.jpg`), await bb3.screenshot());
    }
}

// two opposite corners of a tile: left, top, width, height
const corners = ([left, top, width, height]) => [[left + 6, top + 6], [left + width - 6, top + height - 6]];

// The first touch can only move the encoder focus to the value.
export async function openKeypad(bb3, point, keypad) {
    for (let i = 0; i < 2 && (await activePage(bb3)) === PAGE.MAIN; i++) {
        await touch(bb3, point);
    }
    await waitForPage(bb3, page => page === keypad, `the keypad, from ${point}`);
}

export async function mainPage(bb3, what) {
    await waitForPage(bb3, page => page === PAGE.MAIN, what);
    // the settings go to the module and come back
    await sleep(300);
}

// the list of the ranges opens from the whole tile
export async function openRanges(bb3, tile) {
    for (const point of corners(tile)) {
        await touch(bb3, point);
        await waitForPage(bb3, page => page === INTERNAL_PAGE.SELECT_FROM_ENUM, `the ranges, from ${point}`);
        // outside of the list
        await touch(bb3, [780, 20]);
        await mainPage(bb3, "the list is closed");
    }
}

// the keypad opens from the whole tile
export async function openKeypads(bb3, tile, keypad) {
    for (const point of corners(tile)) {
        await openKeypad(bb3, point, keypad);
        await touch(bb3, keypad === PAGE.NUMERIC_KEYPAD ? KEYPAD_CANCEL : inKeypadWithRanges(KEYPAD_CANCEL));
        await mainPage(bb3, "Cancel");
    }
}
