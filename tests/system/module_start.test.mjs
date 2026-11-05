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

// The start of a module (Module::start): a module that sends its assets but
// doesn't answer the SCPI queries at the start (SYSTem:CHANnel:CATalog?,
// SYSTem:SNO?) is not started, its slot is in error and Resync starts it. The
// *RST of the modules at power up runs before the first remote command.

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";
import { ScpiError } from "../lib/scpi.mjs";

// the module in slot 1 gets no SCPI requests for the first 8 s after BB3+
// started (module-bridge-local.cpp)
const SCPI_DEAF_MS = 8000;

async function scpiError(promise) {
    try {
        await promise;
    } catch (err) {
        assert.ok(err instanceof ScpiError, String(err));
        return err.message;
    }
    assert.fail("no error");
}

test(
    "a module that doesn't answer SCPI at the start is not started, Resync starts it",
    { slots: { 1: "dcp405plus", 2: "demo-psu" }, simOnly: true, env: { EEZ_BB3_SIM_SCPI_DEAF: `1:${SCPI_DEAF_MS}` } },
    async bb3 => {
        const startTime = Date.now();

        // no channels in slot 1, the other module is the first power channel
        assert.match(await scpiError(bb3.query("OUTP? (@101)")), /-224/);
        assert.equal(await bb3.queryInt("SYST:CHAN:COUN?"), 1);
        assert.equal(await bb3.queryInt("SYST:CHAN:SLOT? CH1"), 2);
        await bb3.errors();

        // still in error while the module doesn't answer
        await bb3.write("DEBU:MOD:RESY 1");
        await sleep(500);
        assert.equal(await bb3.queryInt("SYST:CHAN:COUN?"), 1);

        // the module answers now
        await sleep(Math.max(0, SCPI_DEAF_MS + 1000 - (Date.now() - startTime)));
        await bb3.write("DEBU:MOD:RESY 1");
        for (let i = 0; (await bb3.queryInt("SYST:CHAN:COUN?")) != 2; i++) {
            assert.ok(i < 100, "the module is not started");
            await sleep(100);
        }
        assert.equal(await bb3.queryInt("OUTP? (@101)"), 0);
        await bb3.write("INST:SEL (@101)");
        await bb3.write("VOLT 2.5");
        assertNear(await bb3.queryFloat("VOLT?"), 2.5);
        assert.deepEqual(await bb3.errors(), []);
    }
);

// The power up posts a *RST to every module (resetState), the module clients
// send it after they read the module settings (about 300 ms for the
// MIO168+). A remote command waits for it (modules::waitForPostedResets),
// otherwise the *RST turned the output off again.
test(
    "a command right after the start is not undone by the *RST of the modules at power up",
    { slots: { 1: "mio168plus" }, simOnly: true },
    async bb3 => {
        await bb3.write("OUTP ON,(@107)");
        await sleep(1000);
        assert.equal(await bb3.query("OUTP? (@107)"), "1");
        assert.deepEqual(await bb3.errors(), []);
    }
);
