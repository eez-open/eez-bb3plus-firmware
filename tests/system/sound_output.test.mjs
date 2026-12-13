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

// Where BB3+ plays its sounds (bb3/sound.h): the buzzer of the mainboard or an
// audio output of the OS, SYSTem:BEEPer:OUTPut and the Output dropdown of the
// sound settings. SIMUlator:BUZZer? gives the patterns the simulated board
// played, SIMUlator:AUDio? the sound files (src/bb3/sounds) started on the audio
// output. The tests run the simulator with SDL_AUDIODRIVER=dummy, which has one
// audio output.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { Scpi, test } from "../lib/bb3test.mjs";
import { MENU_SETTINGS, PAGE, INTERNAL_PAGE, USER_SWITCH_4, openMainMenu, touch, touchWindow, waitForGui, waitForPage } from "../lib/gui.mjs";

// display coordinates: the Sound tile of the settings page, the Output
// dropdown of the sound settings and the items of its list (56 px apart)
const SETTINGS_SOUND = [694, 263];
const OUTPUT_DROPDOWN = [546, 201];
const outputItem = i => [600, 270 + 56 * i];
const OUTPUT_BUZZER = 0;
const OUTPUT_DEFAULT_AUDIO = 1;
const OUTPUT_FIRST_DEVICE = 2;

// the beep on the buzzer
const BEEP = [250];

// the number of patterns played and the last one
async function buzzer(bb3) {
    const [count, ...pattern] = (await bb3.query("SIMU:BUZZ?")).split(",").map(Number);
    return { count, pattern };
}

// the number of sounds started on the audio output, the file of the last one
// and how long it plays (ms)
async function audio(bb3) {
    const answer = await bb3.query("SIMU:AUD?");
    const match = answer.match(/^(\d+),"(.*)",(\d+)$/);
    assert.ok(match, `SIMU:AUD? ${answer}`);
    return { count: Number(match[1]), fileName: match[2], durationMs: Number(match[3]) };
}

// the quoted names of a list answer
function quotedList(answer) {
    return [...answer.matchAll(/"((?:[^"]|"")*)"/g)].map(match => match[1].replace(/""/g, '"'));
}

// Waits until BB3+ ends after SYSTem:REStart, starts it again and returns the
// new connection.
async function restarted(bb3) {
    bb3.close();
    await bb3.sim.restart();
    const deadline = Date.now() + 20000;
    for (;;) {
        try {
            const scpi = await Scpi.connect(bb3.host, bb3.port);
            scpi.sim = bb3.sim;
            return scpi;
        } catch (err) {
            assert.ok(Date.now() < deadline, err.message);
            await sleep(200);
        }
    }
}

test("SYSTem:BEEPer:OUTPut chooses the buzzer or an audio output", async bb3 => {
    const savedOutput = await bb3.query("SYST:BEEP:OUTP?");
    const savedDevice = await bb3.queryStr("SYST:BEEP:OUTP:DEV?");

    await bb3.write("SYST:BEEP:OUTP AUD");
    assert.equal(await bb3.query("SYST:BEEP:OUTP?"), "AUD");
    await bb3.write("SYST:BEEP:OUTP BUZZER");
    assert.equal(await bb3.query("SYST:BEEP:OUTP?"), "BUZZ");
    await bb3.expectError("SYST:BEEP:OUTP SPEAKER", -224);

    // any name, also of an output that is not connected
    await bb3.write('SYST:BEEP:OUTP:DEV "USB Audio Device Analog Stereo"');
    assert.equal(await bb3.queryStr("SYST:BEEP:OUTP:DEV?"), "USB Audio Device Analog Stereo");
    await bb3.write('SYST:BEEP:OUTP:DEV ""');
    assert.equal(await bb3.queryStr("SYST:BEEP:OUTP:DEV?"), "");
    await bb3.expectError(`SYST:BEEP:OUTP:DEV "${"x".repeat(128)}"`, -222);
    assert.equal(await bb3.queryStr("SYST:BEEP:OUTP:DEV?"), "");

    // the outputs of the OS, "" without any
    const catalog = quotedList(await bb3.query("SYST:BEEP:OUTP:DEV:CAT?"));
    assert.ok(catalog.length >= 1, `the catalog ${JSON.stringify(catalog)}`);

    await bb3.write(`SYST:BEEP:OUTP ${savedOutput}`);
    await bb3.write(`SYST:BEEP:OUTP:DEV "${savedDevice}"`);
    assert.deepEqual(await bb3.errors(), []);
});

test("the buzzer plays the sounds when it is the output", { simOnly: true }, async bb3 => {
    assert.equal(await bb3.query("SYST:BEEP:OUTP?"), "BUZZ");
    const before = await buzzer(bb3);

    // a beep also when the sounds are off
    await bb3.write("SYST:BEEP");
    await sleep(100);
    let now = await buzzer(bb3);
    assert.equal(now.count, before.count + 1);
    assert.deepEqual(now.pattern, BEEP);

    // the audio output, also one that is not connected: not the buzzer
    await bb3.write("SYST:BEEP:OUTP AUD");
    await bb3.write("SYST:BEEP");
    await bb3.write('SYST:BEEP:OUTP:DEV "Not connected"');
    await sleep(300);
    await bb3.write("SYST:BEEP");
    await sleep(300);
    assert.equal((await buzzer(bb3)).count, now.count);

    // the buzzer again; the power down sound has the rhythm of its notes
    await bb3.write("SYST:BEEP:OUTP BUZZ");
    await bb3.write("SYST:BEEP:STAT ON");
    await bb3.write("SYST:POW OFF");
    await sleep(300);
    now = await buzzer(bb3);
    assert.equal(now.count, before.count + 2);
    assert.deepEqual(now.pattern, [100, 75, 100, 75, 200]);
    assert.deepEqual(await bb3.errors(), []);
});

test("the audio output plays the sound files", { simOnly: true }, async bb3 => {
    await bb3.write("SYST:BEEP:OUTP AUD");
    const before = await audio(bb3);

    // as long as the samples of the files
    await bb3.write("SYST:BEEP");
    await sleep(300);
    assert.deepEqual(await audio(bb3), { count: before.count + 1, fileName: "beep.wav", durationMs: 250 });

    await bb3.write("SYST:BEEP:STAT ON");
    await bb3.write("SYST:POW OFF");
    await sleep(300);
    assert.deepEqual(await audio(bb3), { count: before.count + 2, fileName: "power-down.wav", durationMs: 550 });

    // not with the buzzer as the output
    await bb3.write("SYST:BEEP:OUTP BUZZ");
    await bb3.write("SYST:BEEP");
    await sleep(300);
    assert.equal((await audio(bb3)).count, before.count + 2);
    assert.deepEqual(await bb3.errors(), []);
});

// the user switch takes a screenshot (persist_conf::USER_SWITCH_ACTION_SCREENSHOT)
const screenshotSwitchOptions = {
    simOnly: true,
    beforeStart: stateDir => fs.appendFileSync(path.join(stateDir, "storage", "config.txt"), "[user_switch]\n\taction=2\n")
};

test("a screenshot plays the shutter sound", screenshotSwitchOptions, async bb3 => {
    await waitForGui(bb3);
    await bb3.write("SYST:BEEP:STAT ON");
    await bb3.write("SYST:BEEP:KEY:STAT OFF");

    const before = await buzzer(bb3);
    await touchWindow(bb3, USER_SWITCH_4);
    const now = await buzzer(bb3);
    assert.equal(now.count, before.count + 1);
    assert.deepEqual(now.pattern, [15, 50, 15]);

    // the audio output after a sound on the buzzer
    await bb3.write("SYST:BEEP:OUTP AUD");
    const audioBefore = await audio(bb3);
    await touchWindow(bb3, USER_SWITCH_4);
    assert.deepEqual(await audio(bb3), { count: audioBefore.count + 1, fileName: "shutter.wav", durationMs: 237 });
    assert.equal((await buzzer(bb3)).count, now.count);
    assert.deepEqual(await bb3.errors(), []);
});

test("the output is saved in the device settings", { simOnly: true }, async bb3 => {
    await bb3.write("SYST:BEEP:OUTP AUD");
    // a doubled quote is a quote of the name
    await bb3.write('SYST:BEEP:OUTP:DEV "HDMI 1, ""Monitor"""');
    assert.equal(await bb3.query("SYST:BEEP:OUTP:DEV?"), '"HDMI 1, ""Monitor"""');
    // saved in the next second
    await sleep(2000);

    // no answer: BB3+ ends
    bb3._send("SYSTem:REStart\n");
    const own = await restarted(bb3);
    try {
        assert.equal(await own.query("SYST:BEEP:OUTP?"), "AUD");
        assert.equal(await own.query("SYST:BEEP:OUTP:DEV?"), '"HDMI 1, ""Monitor"""');
        assert.deepEqual(await own.errors(), []);
    } finally {
        own.close();
    }
});

test("the Output dropdown of the sound settings", { simOnly: true }, async bb3 => {
    const devices = quotedList(await bb3.query("SYST:BEEP:OUTP:DEV:CAT?")).filter(name => name !== "");
    assert.equal(devices.length, 1, `the outputs of the dummy driver ${JSON.stringify(devices)}`);
    // the beep after a change of the output
    await bb3.write("SYST:BEEP:STAT ON");
    await bb3.write("SYST:BEEP:OUTP AUD");

    await openMainMenu(bb3);
    await touch(bb3, MENU_SETTINGS);
    await touch(bb3, SETTINGS_SOUND);
    await waitForPage(bb3, page => page === PAGE.SYS_SETTINGS_SOUND, "the sound settings");

    async function select(item) {
        await touch(bb3, OUTPUT_DROPDOWN);
        assert.equal(await bb3.queryInt("DEBU:PAGE?"), INTERNAL_PAGE.SELECT_FROM_ENUM);
        await touch(bb3, outputItem(item));
        assert.equal(await bb3.queryInt("DEBU:PAGE?"), PAGE.SYS_SETTINGS_SOUND);
    }

    await select(OUTPUT_FIRST_DEVICE);
    assert.equal(await bb3.query("SYST:BEEP:OUTP?"), "AUD");
    assert.equal(await bb3.queryStr("SYST:BEEP:OUTP:DEV?"), devices[0]);

    await select(OUTPUT_DEFAULT_AUDIO);
    assert.equal(await bb3.query("SYST:BEEP:OUTP?"), "AUD");
    assert.equal(await bb3.queryStr("SYST:BEEP:OUTP:DEV?"), "");

    const before = await buzzer(bb3);
    await select(OUTPUT_BUZZER);
    assert.equal(await bb3.query("SYST:BEEP:OUTP?"), "BUZZ");
    const now = await buzzer(bb3);
    assert.equal(now.count, before.count + 1);
    assert.deepEqual(now.pattern, BEEP);

    assert.deepEqual(await bb3.errors(), []);
});
