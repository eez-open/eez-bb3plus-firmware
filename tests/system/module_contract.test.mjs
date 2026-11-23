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

// What BB3+ takes for granted in every module and doesn't report when it is
// missing ("What has to match" in modules/interface/docs/module_protocol.md):
// - the status bit BB3_OPER_OE_OFF while an output is disabled (a test of the
//   modules with a power channel)
// - the names and the values of the enums BB3+ reads itself, and the names of
//   the module pages: EEZ Studio checks them when it builds a module, so its
//   tables are compared here with bb3-protocol.h and the BB3+ sources. These
//   tests need the EEZ Studio repository (EEZ_STUDIO, default ../studio next
//   to this repository) and are skipped without it.

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { test as nodeTest } from "node:test";
import { setTimeout as sleep } from "node:timers/promises";
import { fileURLToPath, pathToFileURL } from "node:url";

import { test } from "../lib/bb3test.mjs";

const REPO = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
const STUDIO = process.env.EEZ_STUDIO || path.resolve(REPO, "../studio");

////////////////////////////////////////////////////////////////////////////////

const OPER_OE_OFF = 1024;

// BB3+ reads the status of a module every 100 ms
async function waitForOutputOffBit(bb3, expected) {
    let condition;
    for (let i = 0; i < 20; i++) {
        condition = await bb3.queryInt("STAT:OPER:INST:ISUM1:COND?");
        if (((condition & OPER_OE_OFF) != 0) == expected) {
            return;
        }
        await sleep(100);
    }
    assert.fail(`OPER condition ${condition}, BB3_OPER_OE_OFF expected ${expected ? "set" : "cleared"}`);
}

for (const module of ["dcp405plus", "demo-psu"]) {
    test(`${module}: BB3_OPER_OE_OFF is set while the output is disabled`, { slots: { 1: module } }, async bb3 => {
        await bb3.write("INST:SEL CH1");

        await bb3.write("OUTP OFF");
        await waitForOutputOffBit(bb3, true);
        assert.equal(await bb3.queryInt("OUTP?"), 0);

        await bb3.write("VOLT 1");
        await bb3.write("CURR 0.1");
        await bb3.write("OUTP ON");
        await waitForOutputOffBit(bb3, false);
        assert.equal(await bb3.queryInt("OUTP?"), 1);

        await bb3.write("OUTP OFF");
        await waitForOutputOffBit(bb3, true);
    });
}

////////////////////////////////////////////////////////////////////////////////

const SCPI_WIRE_FILE = path.join(STUDIO, "packages/project-editor/features/scpi/scpi-wire.ts");
const CONTRACT_FILE = path.join(STUDIO, "packages/project-editor/features/bb3-module-metadata/bb3-module-contract.ts");
const skip = fs.existsSync(SCPI_WIRE_FILE) && fs.existsSync(CONTRACT_FILE) ? false : `EEZ Studio not found in ${STUDIO}`;

function read(file) {
    return fs.readFileSync(path.join(REPO, file), "utf8");
}

// the members of a C enum by its type name: [{ name, value }]
function cEnum(source, typeName) {
    const match = source.match(new RegExp(`typedef enum \\{([^}]*)\\}\\s*${typeName};`));
    assert.ok(match, `${typeName} not found`);
    let value = -1;
    return match[1]
        .replace(/\/\/.*$/gm, "")
        .split(",")
        .map(member => member.trim())
        .filter(member => member)
        .map(member => {
            const [name, text] = member.split("=").map(part => part.trim());
            value = text != undefined ? parseInt(text, 10) : value + 1;
            return { name, value };
        });
}

// the strings of a C array of string literals, by the name of the array
function cStrings(source, arrayName) {
    const match = source.match(new RegExp(`${arrayName}\\[\\]\\s*=\\s*\\{([^}]*)\\}`));
    assert.ok(match, `${arrayName} not found`);
    return [...match[1].replace(/\/\/.*$/gm, "").matchAll(/"([^"]*)"/g)].map(m => m[1]);
}

nodeTest("EEZ Studio knows the enums BB3+ reads by the names and the values of BB3+", { skip }, async () => {
    const { BB3_STANDARD_ENUMS } = await import(pathToFileURL(SCPI_WIRE_FILE).href);
    const protocol = read("modules/interface/bb3-protocol.h");
    const powerChannels = read("src/bb3/power_channels.h");
    const functionGenerator = read("src/bb3/function-generator/function_generator.cpp");

    // the mnemonics of BB3+ are in the order of the values of the type
    const expected = [
        { cType: "bb3_trigger_mode_t", mnemonics: cStrings(powerChannels, "TRIGGER_MODE_MNEMONICS") },
        { cType: "bb3_list_stop_t", mnemonics: cStrings(powerChannels, "TRIGGER_ON_LIST_STOP_MNEMONICS") },
        { cType: "bb3_waveform_shape_t", mnemonics: cStrings(functionGenerator, "WAVEFORM_MNEMONICS") }
    ];

    for (const { cType, mnemonics } of expected) {
        const values = cEnum(protocol, cType).map(member => member.value);
        assert.equal(mnemonics.length, values.length, cType);

        const standardEnum = BB3_STANDARD_ENUMS.find(standardEnum => standardEnum.cType == cType);
        assert.ok(standardEnum, `${cType} is not in BB3_STANDARD_ENUMS`);
        assert.deepEqual(
            standardEnum.members,
            mnemonics.map((name, i) => ({ name, value: values[i] })),
            cType
        );
    }

    // SOURce:FUNCtion: the names only
    const sourceFunction = BB3_STANDARD_ENUMS.find(standardEnum => standardEnum.headers.includes("SOUR:FUNC"));
    assert.deepEqual(
        sourceFunction.members.map(member => member.name),
        cStrings(functionGenerator, "SOURCE_FUNCTIONS")
    );

    assert.equal(BB3_STANDARD_ENUMS.length, expected.length + 1);
});

nodeTest("EEZ Studio requires the module pages BB3+ requires", { skip }, () => {
    const names = source => {
        const match = source.match(/REQUIRED_PAGES(?:\[\])?\s*=\s*[\[{]([^;]*);/);
        assert.ok(match, "REQUIRED_PAGES not found");
        return [...match[1].matchAll(/"(slot_[a-z_]+)"/g)].map(m => m[1]);
    };

    const studio = names(fs.readFileSync(CONTRACT_FILE, "utf8"));
    assert.ok(studio.length > 0);
    assert.deepEqual(studio, names(read("src/bb3/module/module.cpp")));
});
