#!/usr/bin/env node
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

// The BB3+ Script projects of the tests (EEZ Studio project type "BB3+
// Script"): writes <name>/<name>.eez-project and its script <name>.py. Also
// the example scripts/demo-py-script (its script is not written here, it is
// scripts/demo-py-script/demo-py-script.py).
//
//     node tests/scripts/make.mjs [--build] [--studio FOLDER]
//
// --build: also builds each project with EEZ Studio (headless, with the
// checks of the project editor) into <name>.res, and checks the variable and
// action names and the script metadata in it. FOLDER: the EEZ Studio
// repository with its compiled build folder (default ../studio next to this
// repository, or EEZ_STUDIO).

import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";

const DIR = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.resolve(DIR, "../..");

const { values: options } = parseArgs({
    options: {
        build: { type: "boolean", default: false },
        studio: { type: "string", default: process.env.EEZ_STUDIO || path.resolve(REPO, "../studio") }
    }
});

// stable ids, so a new run doesn't change the projects
function ids(seed) {
    let n = 0;
    return () => {
        const h = crypto.createHash("sha1").update(`${seed}-${n++}`).digest("hex");
        return `${h.slice(0, 8)}-${h.slice(8, 12)}-${h.slice(12, 16)}-${h.slice(16, 20)}-${h.slice(20, 32)}`;
    };
}

////////////////////////////////////////////////////////////////////////////////
// The projects

// A BB3+ Script project, written as EEZ Studio saves it (the keys in its
// order, its default values), so a save in Studio doesn't change it.
// make(helpers) gives the variables, the enums, the actions and the widgets
// of the page. seed: of the object ids (unique per project).
function scriptProject(name, flowSupport, make, { seed = name, masterProject = "..\\..\\..\\src\\bb3-plus-shared.eez-project" } = {}) {
    const id = ids(seed);
    const style = useStyle => ({ isStateStyle: false, objID: id(), useStyle, conditionalStyles: [], childStyles: [] });
    const widget = (type, left, top, width, data, rest, height = 48) => ({
        objID: id(),
        type,
        left,
        top,
        width,
        height,
        customInputs: [],
        customOutputs: [],
        ...data,
        ...rest
    });
    const text = (top, props, useStyle, { left = 24, width = 752, height = 48 } = {}) =>
        widget(
            "TextWidget",
            left,
            top,
            width,
            props.data ? { data: props.data } : {},
            {
                style: style(useStyle),
                timeline: [],
                eventHandlers: [],
                ...(props.text ? { text: props.text } : {}),
                fitToContent: "none"
            },
            height
        );
    const button = (left, label, action, { top = 400, width = 200, height = 48 } = {}) =>
        widget(
            "ButtonWidget",
            left,
            top,
            width,
            {},
            {
                style: style("ui_button"),
                timeline: [],
                eventHandlers: [{ objID: id(), eventName: "CLICKED", handlerType: "action", action, userData: 0 }],
                text: label
            },
            height
        );
    // native: in a project with flow (without flow all are native)
    // widgets that change a variable: the user's edits
    const noStyle = () => ({ isStateStyle: false, objID: id(), conditionalStyles: [], childStyles: [] });
    // a value the user edits with the master action "edit" (the keypad)
    const editValue = (top, data, { left = 24, width = 400, height = 48, useStyle = "ui_text" } = {}) =>
        widget(
            "DisplayDataWidget",
            left,
            top,
            width,
            { data },
            {
                style: style(useStyle),
                timeline: [],
                eventHandlers: [{ objID: id(), eventName: "CLICKED", handlerType: "action", action: "edit", userData: 0 }],
                labelStyle: noStyle(),
                unitStyle: noStyle()
            },
            height
        );
    // a value the user can't edit
    const displayData = (left, top, width, height, data, useStyle) =>
        widget(
            "DisplayDataWidget",
            left,
            top,
            width,
            { data },
            {
                style: style(useStyle),
                timeline: [],
                eventHandlers: [],
                labelStyle: noStyle(),
                unitStyle: noStyle()
            },
            height
        );
    // padding: of the style (the row style has the padding of a 64 px row)
    const switchWidget = (left, top, data, { padding } = {}) =>
        widget("SwitchWidget", left, top, 100, { data }, {
            style: { ...style("ui_switch_row"), ...(padding != undefined ? { padding } : {}) },
            timeline: [],
            eventHandlers: [],
            labelStyle: noStyle(),
            stateTextStyle: noStyle()
        });
    const upDown = (left, top, data, { width = 200, useStyle = "ui_text" } = {}) =>
        widget("UpDownWidget", left, top, width, { data }, {
            style: style(useStyle),
            timeline: [],
            eventHandlers: [],
            buttonsStyle: style("ui_button"),
            downButtonText: "<",
            upButtonText: ">"
        });
    const variable = (name, type, defaultValue, script, native = false) => ({
        objID: id(),
        name,
        type,
        defaultValue,
        persistent: false,
        native,
        ...script
    });
    // flow: (components, connectionLines) of an action with flow
    const action = (name, implementationType, flow) => ({
        objID: id(),
        components: flow ? flow.components : [],
        connectionLines: flow ? flow.connectionLines : [],
        localVariables: [],
        componentGroups: [],
        userProperties: [],
        name,
        ...(implementationType ? { implementationType } : {})
    });
    // a button with flow: the label is an expression, the click runs an action
    const flowButton = (left, label, actionName) =>
        widget("ButtonWidget", left, 400, 200, { data: label }, {
            style: style("ui_button"),
            timeline: [],
            eventHandlers: [{ objID: id(), eventName: "CLICKED", handlerType: "action", action: actionName, userData: 0 }]
        });
    // the flow of an action that sets a variable: Start -> SetVariable
    const setVariableFlow = (variable, value) => {
        const start = { objID: id(), type: "StartActionComponent", left: 0, top: 0, width: 87, height: 24, customInputs: [], customOutputs: [] };
        const set = {
            objID: id(),
            type: "SetVariableActionComponent",
            left: 160,
            top: 0,
            width: 240,
            height: 57,
            customInputs: [],
            customOutputs: [],
            entries: [{ objID: id(), variable, value }]
        };
        return {
            components: [start, set],
            connectionLines: [{ objID: id(), source: start.objID, output: "@seqout", target: set.objID, input: "@seqin" }]
        };
    };
    const enumType = (name, members) => ({
        objID: id(),
        name,
        members: members.map(([name, value]) => ({ objID: id(), name, automaticValue: false, specificValue: value }))
    });
    const { variables, enums, actions, components } = make({
        text,
        button,
        switchWidget,
        upDown,
        editValue,
        displayData,
        flowButton,
        setVariableFlow,
        variable,
        action,
        enumType
    });

    return {
        objID: id(),
        settings: {
            objID: id(),
            general: {
                objID: id(),
                projectVersion: "v3",
                projectType: "bb3-script",
                masterProject,
                extensions: [],
                imports: [],
                flowSupport,
                displayBorderRadius: 0,
                colorBpp: "16",
                bitmapColorFormat: "BGR",
                resourceFiles: [],
                hiddenWidgetLines: "dimmed",
                dimmedLinesOpacity: "20",
                embedBitmaps: true,
                embedFonts: true,
                cacheFonts: false
            },
            eezGui: { objID: id() },
            build: {
                objID: id(),
                configurations: [{ objID: id(), name: "Default" }],
                files: [],
                separateFolderForImagesAndFonts: false,
                imageExportMode: "source",
                fontExportMode: "source",
                fileSystemPath: "",
                lvglInclude: "lvgl/lvgl.h",
                screensLifetimeSupport: false,
                useDockerDesktop: true,
                generateSourceCodeForEezFramework: false,
                compressFlowDefinition: false,
                executionQueueSize: 1000,
                expressionEvaluatorStackSize: 20
            }
        },
        variables: {
            objID: id(),
            globalVariables: variables,
            structures: [],
            enums,
            namedExpressions: []
        },
        actions,
        userPages: [
            {
                objID: id(),
                components,
                connectionLines: [],
                localVariables: [],
                componentGroups: [],
                userProperties: [],
                name: "main",
                style: "ui_screen",
                left: 0,
                top: 0,
                width: 800,
                height: 480,
                createAtStart: true,
                deleteOnScreenUnload: false
            }
        ],
        userWidgets: [],
        styles: [],
        fonts: [],
        bitmaps: [],
        bb3Script: { objID: id(), scriptFile: `${name}.py` },
        colors: [],
        themes: []
    };
}

// The demo script: one variable of each type, two actions, no flow (all the
// variables and actions are native: the script serves them).
function demoScript(name) {
    return scriptProject(name, false, ({ text, button, switchWidget, upDown, editValue, variable, action, enumType }) => ({
        variables: [
            variable("status", "string", '""', { bb3ScriptLabel: "Status" }),
            variable("output_on", "boolean", "false", { bb3ScriptLabel: "Output" }),
            variable("count", "integer", "0", { bb3ScriptLabel: "Count", bb3ScriptMin: 0, bb3ScriptMax: 100 }),
            variable("voltage", "float", "0", {
                bb3ScriptLabel: "Voltage",
                bb3ScriptUnit: "volt",
                bb3ScriptResolution: 0.01,
                bb3ScriptMin: 0,
                bb3ScriptMax: 40
            }),
            variable("mode", "enum:Mode", "0", { bb3ScriptLabel: "Mode" })
        ],
        enums: [
            enumType("Mode", [
                ["Off", 0],
                ["Voltage", 1],
                ["Current", 2]
            ])
        ],
        actions: [action("start"), action("stop")],
        components: [
            text(24, { text: "Demo script" }, "ui_title"),
            text(96, { data: "status" }, "ui_text"),
            editValue(168, "voltage"),
            switchWidget(24, 256, "output_on"),
            upDown(248, 256, "count"),
            button(24, "Start", "start"),
            button(248, "Stop", "stop")
        ]
    }));
}

// With flow: a flow variable and two native ones, a flow action and a native
// one. The build puts the flow ones first in the names (and the metadata).
// The page shows the native variable level in an expression; Apply runs the
// native action apply (the script), Double the action double with flow,
// which sets level = level * 2 (the range of level is 0 - 10).
function demoFlow(name) {
    return scriptProject(name, true, ({ text, flowButton, setVariableFlow, variable, action }) => ({
        variables: [
            variable("level", "integer", "0", { bb3ScriptLabel: "Level", bb3ScriptMin: 0, bb3ScriptMax: 10 }, true),
            variable("counter", "integer", "0", {}),
            variable("message", "string", '""', {}, true)
        ],
        enums: [],
        actions: [action("apply", "native"), action("double", "flow", setVariableFlow("level", "level * 2"))],
        components: [
            text(24, { data: '"Flow script"' }, "ui_title"),
            text(96, { data: '"Level " + level' }, "ui_text"),
            flowButton(24, '"Apply"', "apply"),
            flowButton(248, '"Double"', "double")
        ]
    }));
}

const DEMO_FLOW_EXPECTED = {
    actionNames: ["double", "apply"],
    numNativeActions: 1,
    pageNames: ["main"],
    variables: [
        { name: "counter", valueType: 7, flags: 0, unit: 255, resolution: 0, label: "", enumMembers: [] },
        { name: "level", valueType: 7, flags: 1 | 2 | 4, unit: 255, resolution: 0, min: 0, max: 10, label: "Level", enumMembers: [] },
        { name: "message", valueType: 14, flags: 1, unit: 255, resolution: 0, label: "", enumMembers: [] }
    ]
};

const DEMO_FLOW_PY = `# The script of the demo-flow project of the tests.
import bb3

bb3.run()
`;

const DEMO_SCRIPT_PY = `# The script of the demo-script project of the tests.
import bb3

print(bb3.scpi("*IDN?"))
bb3.run()
`;

// what the build must write: the names and the metadata of the variables
// (eez-framework value types: BOOLEAN 2, INT32 7, FLOAT 11, STRING_ASSET 14;
// units: VOLT 1, none 255)
const DEMO_SCRIPT_EXPECTED = {
    actionNames: ["start", "stop"],
    numNativeActions: 2,
    pageNames: ["main"],
    variables: [
        { name: "status", valueType: 14, flags: 1, unit: 255, resolution: 0, label: "Status", enumMembers: [] },
        { name: "output_on", valueType: 2, flags: 1, unit: 255, resolution: 0, label: "Output", enumMembers: [] },
        { name: "count", valueType: 7, flags: 1 | 2 | 4, unit: 255, resolution: 0, min: 0, max: 100, label: "Count", enumMembers: [] },
        { name: "voltage", valueType: 11, flags: 1 | 2 | 4, unit: 1, resolution: 0.01, min: 0, max: 40, label: "Voltage", enumMembers: [] },
        {
            name: "mode",
            valueType: 7,
            flags: 1 | 8,
            unit: 255,
            resolution: 0,
            label: "Mode",
            enumMembers: [
                [0, "Off"],
                [1, "Voltage"],
                [2, "Current"]
            ]
        }
    ]
};

// The example scripts/demo-py-script (see its README.md): a voltage ramp on
// channel 1 of the module in slot 1. No flow, the script serves everything.
function exampleScript(name) {
    return scriptProject(
        name,
        false,
        ({ text, button, switchWidget, upDown, editValue, displayData, variable, action }) => {
            const volt = (label, resolution, range) => ({
                bb3ScriptLabel: label,
                bb3ScriptUnit: "volt",
                bb3ScriptResolution: resolution,
                ...(range ? { bb3ScriptMin: range[0], bb3ScriptMax: range[1] } : {})
            });
            // a label left of its value
            const label = (top, caption, left = 24, width = 200) => text(top, { text: caption }, "ui_label", { left, width });
            const value = { left: 240, width: 220, useStyle: "ui_value" };
            return {
                variables: [
                    variable("module", "string", '""', { bb3ScriptLabel: "Module" }),
                    variable("u_from", "float", "1", volt("From", 0.01, [0, 40])),
                    variable("u_to", "float", "10", volt("To", 0.01, [0, 40])),
                    variable("steps", "integer", "9", { bb3ScriptLabel: "Steps", bb3ScriptMin: 1, bb3ScriptMax: 100 }),
                    variable("step_time", "float", "0.5", {
                        bb3ScriptLabel: "Step time",
                        bb3ScriptUnit: "second",
                        bb3ScriptResolution: 0.1,
                        bb3ScriptMin: 0.2,
                        bb3ScriptMax: 10
                    }),
                    variable("u_mon", "float", "0", volt("Measured", 0.001)),
                    variable("output", "boolean", "false", { bb3ScriptLabel: "Output" }),
                    variable("state", "string", '""', { bb3ScriptLabel: "State" })
                ],
                enums: [],
                actions: [action("start"), action("stop"), action("exit")],
                components: [
                    text(16, { text: "Voltage ramp" }, "ui_title", { width: 500 }),
                    button(656, "Exit", "exit", { top: 16, width: 120 }),
                    label(80, "Module in slot 1"),
                    text(80, { data: "module" }, "ui_text", { left: 240, width: 536 }),
                    label(136, "From"),
                    editValue(136, "u_from", value),
                    label(200, "To"),
                    editValue(200, "u_to", value),
                    label(264, "Steps"),
                    upDown(240, 264, "steps", { width: 220, useStyle: "ui_value" }),
                    label(328, "Step time"),
                    editValue(328, "step_time", value),
                    label(136, "Measured", 496, 280),
                    displayData(496, 184, 280, 64, "u_mon", "ui_readout_l"),
                    label(264, "Output", 496, 160),
                    switchWidget(676, 264, "output", { padding: "0" }),
                    text(328, { data: "state" }, "ui_body_muted", { left: 496, width: 280 }),
                    button(24, "Start", "start"),
                    button(248, "Stop", "stop")
                ]
            };
        },
        { seed: `scripts/${name}`, masterProject: "..\\..\\src\\bb3-plus-shared.eez-project" }
    );
}

const EXAMPLE_SCRIPT_EXPECTED = {
    actionNames: ["start", "stop", "exit"],
    numNativeActions: 3,
    pageNames: ["main"],
    variables: [
        { name: "module", valueType: 14, flags: 1, unit: 255, resolution: 0, label: "Module", enumMembers: [] },
        { name: "u_from", valueType: 11, flags: 1 | 2 | 4, unit: 1, resolution: 0.01, min: 0, max: 40, label: "From", enumMembers: [] },
        { name: "u_to", valueType: 11, flags: 1 | 2 | 4, unit: 1, resolution: 0.01, min: 0, max: 40, label: "To", enumMembers: [] },
        { name: "steps", valueType: 7, flags: 1 | 2 | 4, unit: 255, resolution: 0, min: 1, max: 100, label: "Steps", enumMembers: [] },
        {
            name: "step_time",
            valueType: 11,
            flags: 1 | 2 | 4,
            unit: 8,
            resolution: 0.1,
            min: Math.fround(0.2),
            max: 10,
            label: "Step time",
            enumMembers: []
        },
        { name: "u_mon", valueType: 11, flags: 1, unit: 1, resolution: 0.001, label: "Measured", enumMembers: [] },
        { name: "output", valueType: 2, flags: 1, unit: 255, resolution: 0, label: "Output", enumMembers: [] },
        { name: "state", valueType: 14, flags: 1, unit: 255, resolution: 0, label: "State", enumMembers: [] }
    ]
};

// dir: the folder of the project (default: the folder of make.mjs);
// script: null if the script isn't written here
const projects = {
    "demo-script": { json: demoScript("demo-script"), script: DEMO_SCRIPT_PY, expected: DEMO_SCRIPT_EXPECTED },
    "demo-flow": { json: demoFlow("demo-flow"), script: DEMO_FLOW_PY, expected: DEMO_FLOW_EXPECTED },
    "scripts/demo-py-script": {
        json: exampleScript("demo-py-script"),
        script: null,
        expected: EXAMPLE_SCRIPT_EXPECTED,
        dir: path.join(REPO, "scripts", "demo-py-script")
    }
};

////////////////////////////////////////////////////////////////////////////////
// Reading a built .res

// an LZ4 block (the assets data after its header)
function lz4Decompress(input, size) {
    const output = Buffer.alloc(size);
    let i = 0;
    let o = 0;
    while (i < input.length) {
        const token = input[i++];
        let literals = token >> 4;
        if (literals == 15) {
            let b;
            do {
                b = input[i++];
                literals += b;
            } while (b == 255);
        }
        input.copy(output, o, i, i + literals);
        i += literals;
        o += literals;
        if (i >= input.length) {
            break;
        }
        const distance = input[i] | (input[i + 1] << 8);
        i += 2;
        let match = (token & 15) + 4;
        if ((token & 15) == 15) {
            let b;
            do {
                b = input[i++];
                match += b;
            } while (b == 255);
        }
        for (let k = 0; k < match; k++, o++) {
            output[o] = output[o - distance];
        }
    }
    if (o != size) {
        throw new Error(`LZ4: ${o} bytes instead of ${size}`);
    }
    return output;
}

// The Assets struct of eez-framework (core/assets.h) from its field
// "settings" on, the offsets are relative to the field.
const ASSETS_ACTION_NAMES = 40;
const ASSETS_VARIABLE_NAMES = 48;
const ASSETS_METADATA = 68;

function readRes(file) {
    const data = fs.readFileSync(file);
    if (data.toString("latin1", 0, 4) != "~eez") {
        throw new Error(`${file}: not compressed assets`);
    }
    const assetsType = data[6];
    const compression = data[7];
    if (compression != 0) {
        throw new Error(`${file}: compression ${compression}, LZ4 expected`);
    }
    const buffer = lz4Decompress(data.subarray(12), data.readUInt32LE(8));

    const ptr = offset => {
        const relative = buffer.readInt32LE(offset);
        return relative == 0 ? null : offset + relative;
    };
    const string = offset => {
        const at = ptr(offset);
        return at == null ? null : buffer.toString("utf8", at, buffer.indexOf(0, at));
    };
    const list = (offset, item) => {
        const count = buffer.readUInt32LE(offset);
        const items = ptr(offset + 4);
        const result = [];
        for (let k = 0; k < count; k++) {
            result.push(item(items + 4 * k));
        }
        return result;
    };

    const variableNames = list(ASSETS_VARIABLE_NAMES, string);
    const actionNames = list(ASSETS_ACTION_NAMES, string);
    const metadata = ptr(ASSETS_METADATA);
    const version = buffer.readUInt16LE(metadata);
    const numNativeActions = buffer.readUInt16LE(metadata + 2);
    const variables = list(metadata + 4, at => {
        const v = ptr(at);
        const flags = buffer[v + 2];
        const result = {
            valueType: buffer.readUInt16LE(v),
            flags,
            unit: buffer[v + 3],
            resolution: Math.round(buffer.readFloatLE(v + 4) * 1e6) / 1e6,
            label: string(v + 16),
            enumMembers: list(v + 20, at => {
                const m = ptr(at);
                return [buffer.readInt32LE(m), string(m + 4)];
            })
        };
        if (flags & 2) {
            result.min = buffer.readFloatLE(v + 8);
        }
        if (flags & 4) {
            result.max = buffer.readFloatLE(v + 12);
        }
        return result;
    });
    variables.forEach((variable, index) => (variable.name = variableNames[index]));
    const pageNames = list(metadata + 12, at => {
        const name = ptr(at);
        return buffer.toString("utf8", name, buffer.indexOf(0, name));
    });
    return { assetsType, version, actionNames, numNativeActions, variables, pageNames };
}

////////////////////////////////////////////////////////////////////////////////

function build(projectFile) {
    const electron = path.join(options.studio, "node_modules", "electron", "dist", process.platform == "win32" ? "electron.exe" : "electron");
    const env = { ...process.env, EEZ_CHECK_PROJECT: "1" };
    delete env.ELECTRON_RUN_AS_NODE;
    const result = spawnSync(electron, [".", "--build-project", projectFile], { cwd: options.studio, env, encoding: "utf8", maxBuffer: 64 * 1024 * 1024 });
    const output = (result.stdout + result.stderr)
        .split(/\r?\n/)
        .filter(line => line && !/disk_cache|gpu_disk_cache|cache_util_win/.test(line));
    const problems = output.filter(
        line => /error|warning/i.test(line) && !/^Checks: 0 errors, 0 warnings|^No error and no warning detected/.test(line)
    );
    if (result.status != 0 || !output.some(line => line.includes("Build successfully finished")) || problems.length > 0) {
        throw new Error(`${projectFile}: the build failed\n${output.join("\n")}`);
    }
}

let failed = false;
for (const [key, { json, script, expected, dir = path.join(DIR, key) }] of Object.entries(projects)) {
    const name = path.basename(key);
    fs.mkdirSync(dir, { recursive: true });
    const projectFile = path.join(dir, `${name}.eez-project`);
    // as EEZ Studio writes it: no line end at the end
    fs.writeFileSync(projectFile, JSON.stringify(json, null, 2));
    if (script != null) {
        fs.writeFileSync(path.join(dir, `${name}.py`), script);
    }
    console.log(`${key}/${name}.eez-project`);

    if (options.build) {
        build(projectFile);
        const res = readRes(path.join(dir, `${name}.res`));
        try {
            // assets type 9: BB3+ Script, script metadata version 1
            assert.deepEqual(res, { assetsType: 9, version: 1, ...expected });
            console.log(`${key}/${name}.res: built, the names and the metadata are as expected`);
        } catch (err) {
            console.log(`${key}/${name}.res: not as expected
${err.message}`);
            failed = true;
        }
    }
}
process.exit(failed ? 1 : 0);
