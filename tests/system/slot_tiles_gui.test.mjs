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
// and the BIO2210, in the Overview and in their sections: a tap anywhere on an
// analog input of the MIO168+ selects its range, a tap anywhere on an analog
// output opens the numeric keypad, with the ranges for AOUT2 of the MIO168+.
// The Overview of the max view: overview_gui.test.mjs.

import assert from "node:assert/strict";

import { test } from "../lib/bb3test.mjs";
import { PAGE, selectSection, showAllOnMainPage, waitForGui } from "../lib/gui.mjs";
import { openKeypads, openRanges, picture } from "../lib/slot_tiles.mjs";

const COLUMNS = 0;
const ROWS = 2;
const MAX = 4;

const options = (module, layout) => ({
    slots: { 1: module },
    simOnly: true,
    beforeStart: showAllOnMainPage(`layout=${layout}`)
});

// sections of the menu
const ANALOG_INPUTS = 3;                // of the MIO168+
const ANALOG_OUTPUTS = 5;

// The tiles of AIN1, AOUT2 and AOUT3 of the MIO168+, of AOUT2 of the BIO2210:
// left, top, width, height.
const VIEWS = [
    {
        name: "column view", layout: COLUMNS,
        mio168plus: {
            overview: { ain1: [93, 99, 167, 34], aout2: [93, 290, 167, 34], aout3: [93, 328, 167, 34] },
            sections: { ain1: [12, 111, 248, 80], aout2: [12, 199, 248, 80], aout3: [12, 287, 248, 80] }
        },
        bio2210: { overview: [105, 338, 155, 36], section: [12, 199, 248, 80] }
    },
    {
        name: "row view", layout: ROWS,
        mio168plus: {
            overview: { ain1: [228, 48, 206, 29], aout2: [438, 80, 200, 29], aout3: [438, 112, 200, 29] },
            sections: { ain1: [72, 47, 171, 126], aout2: [251, 47, 171, 126], aout3: [430, 47, 171, 126] }
        },
        bio2210: { overview: [510, 112, 112, 61], section: [431, 47, 351, 126] }
    },
    {
        name: "max view", layout: MAX,
        mio168plus: {
            sections: { ain1: [12, 157, 300, 152], aout2: [404, 107, 384, 152], aout3: [12, 267, 384, 152] }
        },
        bio2210: { section: [404, 107, 316, 152] }
    }
];

for (const { name, layout, mio168plus, bio2210 } of VIEWS) {
    test(`mio168plus ${name}: a tap anywhere on the tile of an analog input or output`, options("mio168plus", layout), async bb3 => {
        await waitForGui(bb3);
        const { overview, sections } = mio168plus;
        if (overview) {
            await openRanges(bb3, overview.ain1);
            await openKeypads(bb3, overview.aout2, PAGE.NUMERIC_KEYPAD_WITH_RANGES);
            await openKeypads(bb3, overview.aout3, PAGE.NUMERIC_KEYPAD);
            await picture(bb3, `mio168plus-overview-${layout}`);
        }
        await selectSection(bb3, layout, ANALOG_INPUTS);
        await openRanges(bb3, sections.ain1);
        await picture(bb3, `mio168plus-ain-${layout}`);
        await selectSection(bb3, layout, ANALOG_OUTPUTS);
        await openKeypads(bb3, sections.aout2, PAGE.NUMERIC_KEYPAD_WITH_RANGES);
        await openKeypads(bb3, sections.aout3, PAGE.NUMERIC_KEYPAD);
        await picture(bb3, `mio168plus-aout-${layout}`);
        assert.deepEqual(await bb3.errors(), []);
    });

    test(`bio2210 ${name}: a tap anywhere on the tile of an analog output`, options("bio2210", layout), async bb3 => {
        await waitForGui(bb3);
        if (bio2210.overview) {
            await openKeypads(bb3, bio2210.overview, PAGE.NUMERIC_KEYPAD);
        }
        await selectSection(bb3, layout, ANALOG_OUTPUTS);
        await openKeypads(bb3, bio2210.section, PAGE.NUMERIC_KEYPAD);
        await picture(bb3, `bio2210-aout-${layout}`);
        assert.deepEqual(await bb3.errors(), []);
    });
}
