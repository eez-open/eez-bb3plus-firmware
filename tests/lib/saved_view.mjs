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

// How a recording, a DLOG file or the history of a module is shown, as BB3+ keeps it in the database of the
// history (src/bb3/history/saved_view.h), and as the display shows it.

import assert from "node:assert/strict";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { DatabaseSync } from "node:sqlite";
import { setTimeout as sleep } from "node:timers/promises";

import { readEdits } from "./dlog.mjs";
import { PAGE, activePage, touch } from "./gui.mjs";
import { PushClient, stableDisplayImage } from "./push.mjs";

// display coordinates: the bar of the history page
const START = [280, 452];
const START_BACKGROUND = [206, 460];

// The values by their names, undefined: nothing is kept.
function readView(bb3, query, parameter) {
    // a copy: BB3+ has the database locked
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), "bb3-view-"));
    try {
        for (const name of ["history.db", "history.db-wal"]) {
            const file = path.join(bb3.sim.stateDir, "history", name);
            if (fs.existsSync(file)) {
                fs.copyFileSync(file, path.join(dir, name));
            }
        }
        const database = new DatabaseSync(path.join(dir, "history.db"));
        try {
            const text = database.prepare(query).get(parameter)?.view;
            return text ? Object.fromEntries(text.trim().split("\n").map(line => line.split("="))) : undefined;
        } finally {
            database.close();
        }
    } finally {
        fs.rmSync(dir, { recursive: true, force: true });
    }
}

// once condition(view) is true, or after the timeout
async function waitForView(bb3, query, parameter, condition, timeoutMs = 5000) {
    for (const end = Date.now() + timeoutMs; ; await sleep(200)) {
        let view;
        try {
            view = readView(bb3, query, parameter);
        } catch (err) {
            // it was copied while it was written
            if (Date.now() > end) {
                throw err;
            }
            continue;
        }
        if ((view && condition(view)) || Date.now() > end) {
            return view;
        }
    }
}

// The view of a recording of the history (its id) once condition(view) is true, or the one after some time.
export const recordingView = (bb3, id, condition) => waitForView(bb3, "SELECT view FROM recordings WHERE id = ?", id, condition);

// The same of a DLOG file, its path in the storage: the edits at its end (readEdits in dlog.mjs).
export async function fileEdits(bb3, filePath, condition, timeoutMs = 5000) {
    for (const end = Date.now() + timeoutMs; ; await sleep(200)) {
        const edits = readEdits(path.join(bb3.sim.stateDir, "storage", filePath));
        if ((edits && condition(edits)) || Date.now() > end) {
            return edits;
        }
    }
}

// The same of the history of a module, by its source in SENS:HIST:CAT?.
export const moduleView = (bb3, key, condition) => waitForView(bb3, "SELECT view FROM sources WHERE key = ?", key, condition);

// run(picture): picture() is the display once it doesn't change. On the history page the focus, which is
// not kept, is on Start.
export async function withPictures(bb3, run) {
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    try {
        assert.deepEqual(await push.command("SUBS:DISP 20"), []);
        await run(async () => {
            await sleep(700);
            const image = await stableDisplayImage(push);
            // the field with the focus is blue
            if (await activePage(bb3) !== PAGE.HISTORY || (image.pixel(...START_BACKGROUND) & 0xFF) > 200) {
                return image;
            }
            await touch(bb3, START);
            return await stableDisplayImage(push);
        });
    } finally {
        push.close();
    }
}

// run(bb3): with BB3+ started again
export async function afterRestart(bb3, run) {
    await bb3.sim.kill();
    const again = await bb3.sim.startAgain();
    again.host = bb3.host;
    again.sim = bb3.sim;
    try {
        await run(again);
        assert.deepEqual(await again.errors(), []);
    } finally {
        again.close();
    }
}
