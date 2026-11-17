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

// The push port catalog (FRAME_FIELD_CATALOG) of the sampled fields: their
// labels, bits and colors from the module metadata, the user's labels and
// colors of their slots, channels and pins, and the catalog sent again when
// one of those changes. The expected colors come from the projects: the field
// colors are module colors (a value for each master theme), the slot and
// channel colors are master colors.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

import { REPO_ROOT, test } from "../lib/bb3test.mjs";
import { FRAME_FIELD_CATALOG, PushClient } from "../lib/push.mjs";

const FRAME_FIELD_VALUES = 6;
const BB3_FIELD_FLAG_SAMPLED = 1 << 1;

const options = { slots: { 1: "dcp405plus", 2: "mio168plus", 3: "demo-psu" }, simOnly: true };

const readProject = (...parts) => JSON.parse(fs.readFileSync(path.join(...parts), "utf8"));
const master = readProject(REPO_ROOT, "src", "bb3-plus-shared.eez-project");
const MODULE_PROJECTS = {
    1: readProject(REPO_ROOT, "..", "dib-dcp405plus-fw", "Core", "Src", "dcp405", "dib-module-dcp405.eez-project"),
    2: readProject(REPO_ROOT, "..", "dib-mio168plus-fw", "Core", "Src", "mio168", "dib-module-mio168.eez-project"),
    3: readProject(REPO_ROOT, "eez-bb3plus-module-interface", "examples", "module-demo-psu", "module-demo-psu.eez-project")
};

// the value of the master color in each theme, as BB3+ sends it
function colorPerTheme(name) {
    const index = master.colors.findIndex(color => color.name === name);
    assert.notEqual(index, -1, name);
    return master.themes.map(theme => `${theme.name}=${theme.colors[index].toUpperCase()}`).join(";");
}

// the same for a module color of the module in the slot
function moduleColorPerTheme(slot, name) {
    const color = MODULE_PROJECTS[slot].colors.find(color => color.name === name);
    assert.ok(color, `slot ${slot}: no module color ${name}`);
    return master.themes.map(theme => `${theme.name}=${color.themeValues[theme.name].toUpperCase()}`).join(";");
}

// the user color c (SYST:SLOT:COL, SYST:CHAN:COL) is the master color
// channel<c>
const userColor = color => colorPerTheme(`channel${color}`);

// the sampled fields of the workspace modules, as their projects have them
// (color: a module color)
const SAMPLED_FIELDS = {
    1: {
        ch_u_mon: { label: "U", bits: 0, color: "voltage", channel: 0 },
        ch_i_mon: { label: "I", bits: 0, color: "current", channel: 0 }
    },
    2: {
        din: { label: "DIN", bits: 8, color: "din", channel: 0 },
        "ain[0].value": { label: "AIN1", bits: 0, color: "ain1", channel: 2 },
        "ain[1].value": { label: "AIN2", bits: 0, color: "ain2", channel: 3 },
        "ain[2].value": { label: "AIN3", bits: 0, color: "ain3", channel: 4 },
        "ain[3].value": { label: "AIN4", bits: 0, color: "ain4", channel: 5 }
    },
    3: {
        u_mon: { label: "U", bits: 0, color: "voltage", channel: 0 },
        i_mon: { label: "I", bits: 0, color: "current", channel: 0 },
        din: { label: "DIN", bits: 4, color: "din", channel: 1 }
    }
};

async function waitFor(condition, what) {
    for (let i = 0; i < 60; i++) {
        if (condition()) {
            return;
        }
        await sleep(50);
    }
    assert.fail(`no ${what}`);
}

async function subscribe(bb3) {
    const push = await PushClient.connect(bb3.host, bb3.sim.pushPort);
    await push.command("SUBS:FIEL 100");
    await waitFor(() => [1, 2, 3].every(slot => push.catalogs(slot).some(catalog => catalog.state === "ok")), "catalogs");
    return push;
}

const lastCatalog = (push, slot) => push.catalogs(slot).at(-1);
const field = (catalog, name) => catalog.fields.find(field => field.name === name);

// a new catalog of the slot after the change, followed by all the values
async function catalogAfter(push, slot, change) {
    const count = push.catalogs(slot).length;
    await change();
    await waitFor(() => push.catalogs(slot).length > count, `new catalog of slot ${slot}`);
    const index = push.frames.findLastIndex(([type, payload]) => type === FRAME_FIELD_CATALOG && JSON.parse(payload.toString("utf8")).slot === slot);
    await waitFor(() => push.frames.slice(index).some(([type, payload]) => type === FRAME_FIELD_VALUES && payload[0] === slot), `values of slot ${slot}`);
    return lastCatalog(push, slot);
}

test("push catalog: the label, bits and color of each sampled field", options, async bb3 => {
    const push = await subscribe(bb3);
    try {
        for (const [slot, fields] of Object.entries(SAMPLED_FIELDS)) {
            const catalog = lastCatalog(push, Number(slot));
            const sampled = catalog.fields.filter(field => field.flags & BB3_FIELD_FLAG_SAMPLED);
            assert.deepEqual(sampled.map(field => field.name).sort(), Object.keys(fields).sort(), `slot ${slot}`);
            for (const [name, expected] of Object.entries(fields)) {
                const actual = field(catalog, name);
                assert.equal(actual.label, expected.label, name);
                assert.equal(actual.bits, expected.bits, name);
                assert.equal(actual.color, moduleColorPerTheme(Number(slot), expected.color), name);
                assert.equal(actual.channel, expected.channel, name);
                assert.equal("pinLabels" in actual, expected.bits > 0, name);
            }
            // the other fields have none of these
            for (const other of catalog.fields.filter(field => !(field.flags & BB3_FIELD_FLAG_SAMPLED))) {
                assert.equal("label" in other || "color" in other || "channelLabel" in other, false, other.name);
            }
        }
    } finally {
        push.close();
    }
});

test("push catalog: the default labels and colors of the slots, channels and pins", options, async bb3 => {
    const push = await subscribe(bb3);
    try {
        const dcp = lastCatalog(push, 1);
        const mio = lastCatalog(push, 2);
        const demo = lastCatalog(push, 3);

        assert.equal(dcp.slotLabel, "DCP405+ #1");
        assert.equal(mio.slotLabel, "MIO168+ #2");
        assert.equal(demo.slotLabel, `${demo.moduleName} #3`);

        // a power channel: CHn, its color is the one of CHn
        assert.equal(field(dcp, "ch_u_mon").channelLabel, "Ch1");
        assert.equal(field(dcp, "ch_u_mon").channelColor, userColor(1));
        assert.equal(field(demo, "u_mon").channelLabel, "Ch2");
        assert.equal(field(demo, "u_mon").channelColor, userColor(2));

        // the other channels: the label from the channel type, the color of
        // the slot
        assert.equal(field(mio, "din").channelLabel, "DIN");
        assert.equal(field(mio, "ain[0].value").channelLabel, "AIN1");
        assert.equal(field(mio, "ain[3].value").channelLabel, "AIN4");
        assert.equal(field(mio, "ain[0].value").channelColor, mio.slotColor);
        assert.equal(field(demo, "din").channelColor, demo.slotColor);
        assert.match(mio.slotColor, /^Dark=#[0-9A-F]{6};Light=#[0-9A-F]{6};Legacy=#[0-9A-F]{6}$/);

        assert.deepEqual(field(mio, "din").pinLabels, ["DIN1", "DIN2", "DIN3", "DIN4", "DIN5", "DIN6", "DIN7", "DIN8"]);
        assert.deepEqual(field(demo, "din").pinLabels, ["DIN1", "DIN2", "DIN3", "DIN4"]);
    } finally {
        push.close();
    }
});

test("push catalog: sent again with the values when a label or a color changes", options, async bb3 => {
    const push = await subscribe(bb3);
    try {
        let catalog = await catalogAfter(push, 2, () => bb3.write('SYST:SLOT:LAB 2,"Bench"'));
        assert.equal(catalog.slotLabel, "Bench");

        catalog = await catalogAfter(push, 2, () => bb3.write("SYST:SLOT:COL 2,3"));
        assert.equal(catalog.slotColor, userColor(3));
        assert.equal(field(catalog, "ain[1].value").channelColor, userColor(3));

        catalog = await catalogAfter(push, 2, () => bb3.write('SYST:CHAN:LAB (@203),"Temp"'));
        assert.equal(field(catalog, "ain[0].value").channelLabel, "Temp");
        assert.equal(field(catalog, "ain[1].value").channelLabel, "AIN2");

        catalog = await catalogAfter(push, 2, () => bb3.write('SYST:CHAN:PIN:LAB (@201),2,"Stop"'));
        assert.deepEqual(field(catalog, "din").pinLabels.slice(0, 3), ["DIN1", "Stop", "DIN3"]);

        catalog = await catalogAfter(push, 1, () => bb3.write("SYST:CHAN:COL (@101),5"));
        assert.equal(field(catalog, "ch_i_mon").channelColor, userColor(5));

        catalog = await catalogAfter(push, 1, () => bb3.write('SYST:CHAN:LAB (@101),"Main"'));
        assert.equal(field(catalog, "ch_u_mon").channelLabel, "Main");

        // the label and the color of the fields come from the module
        assert.equal(field(catalog, "ch_u_mon").label, "U");
        assert.equal(field(catalog, "ch_u_mon").color, moduleColorPerTheme(1, "voltage"));
    } finally {
        push.close();
    }
});
