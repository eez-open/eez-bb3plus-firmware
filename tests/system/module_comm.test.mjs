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

// The communication with a started module (ModuleComm): a module that stops
// sending, while the exchanges go on, is put in error when it hasn't answered
// 5 requests in a row over 5 s (ModuleComm::checkUnansweredRequests). This
// happened on USB when the DCP405+ lost the completion of an IN transfer
// (ISSUES DCP-13, BB3-33). The simulator drops the frames of the module
// (EEZ_BB3_SIM_MUTE, module-bridge-local.cpp).
//
// The requests to a module go one at a time: the requests of the test and the
// polling of BB3+ (ScpiClient, e.g. *STB?), any of them can be the one that
// times out. The tests check the errors BB3+ reports in the debug log.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { ScpiError } from "../lib/scpi.mjs";

const slots = { 1: "demo-psu" };

// the frames of the module in slot 1 are dropped from MUTE_START_MS after
// BB3+ sent the first frame, the test starts before that
const MUTE_START_MS = 5000;

const NO_RESPONSE = /no response for/;
const DECLARED_IN_ERROR = /^Declared in error, the module didn't answer \d+ requests in \d+ ms$/;

function options(muteMs) {
    return {
        slots,
        simOnly: true,
        env: { EEZ_BB3_SIM_MUTE: `1:${MUTE_START_MS}:${muteMs}` },
        beforeStart: stateDir => {
            fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[debug_log]\n\tlevel=1\n");
        }
    };
}

// the errors of the module host in the debug log (reportModuleError,
// ModuleComm::reportError), written every 200 ms
function moduleErrors(bb3) {
    const dir = path.join(bb3.sim.stateDir, "storage", "Debug");
    const messages = [];
    for (const file of fs.readdirSync(dir).filter(name => name.endsWith(".jsonl")).sort()) {
        for (const line of fs.readFileSync(path.join(dir, file), "utf8").split("\n")) {
            if (line) {
                const record = JSON.parse(line);
                if (record.cat === "module" && record.sev === "error" && record.msg) {
                    messages.push(record.msg);
                }
            }
        }
    }
    return messages;
}

// VOLT? of the selected channel, a request to the module. It fails while the
// module is silent (-240) and when its slot is in error (its commands are
// unregistered).
async function queryVolt(bb3) {
    try {
        return await bb3.queryFloat("VOLT?");
    } catch (err) {
        if (!(err instanceof ScpiError)) {
            throw err;
        }
        await bb3.errors();
        return undefined;
    }
}

// the test starts after the first frame, so its time is behind the time of
// the hook: the silence has ended when this returns
async function waitUntilSilenceEnded(startTime, muteMs) {
    await sleep(Math.max(0, MUTE_START_MS + muteMs + 500 - (Date.now() - startTime)));
}

const LONG_MUTE_MS = 12000;

test("a module that stops sending is put in error, Resync brings it back", options(LONG_MUTE_MS), async bb3 => {
    const startTime = Date.now();

    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 5");
    assertNear(await bb3.queryFloat("VOLT?"), 5);

    // silent: the requests time out, then the slot is put in error
    while (!moduleErrors(bb3).some(msg => DECLARED_IN_ERROR.test(msg))) {
        assert.ok(Date.now() - startTime < MUTE_START_MS + LONG_MUTE_MS, "slot 1 not in error");
        await queryVolt(bb3);
        await sleep(100);
    }
    const errors = moduleErrors(bb3);
    const declaredAt = errors.findIndex(msg => DECLARED_IN_ERROR.test(msg));
    assert.ok(errors.slice(0, declaredAt).filter(msg => NO_RESPONSE.test(msg)).length >= 2, String(errors));

    // in error also when the module sends again, until Resync
    await waitUntilSilenceEnded(startTime, LONG_MUTE_MS);
    assert.equal(await queryVolt(bb3), undefined);

    await bb3.write("DEBU:MOD:RESY 1");
    for (let i = 0; (await queryVolt(bb3)) === undefined; i++) {
        assert.ok(i < 50, "slot 1 is still in error after Resync");
        await sleep(100);
    }
    assertNear(await bb3.queryFloat("VOLT?"), 5);
    assert.deepEqual(await bb3.errors(), []);
});

const SHORT_MUTE_MS = 1000;

// The requests the module didn't answer are counted from its last answer: a
// short silence, with requests that time out, doesn't put the slot in error.
test("a module silent for 1 s is not put in error", options(SHORT_MUTE_MS), async bb3 => {
    const startTime = Date.now();

    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 5");

    // requests all the time, before, during and after the silence
    while (Date.now() - startTime < MUTE_START_MS + SHORT_MUTE_MS + 2500) {
        await queryVolt(bb3);
        await sleep(100);
    }
    await sleep(500);
    const errors = moduleErrors(bb3);
    assert.ok(errors.some(msg => NO_RESPONSE.test(msg)), `no request timed out: ${errors}`);
    assert.ok(!errors.some(msg => /^Declared in error/.test(msg)), String(errors));

    assertNear(await bb3.queryFloat("VOLT?"), 5);
    assert.deepEqual(await bb3.errors(), []);
});
