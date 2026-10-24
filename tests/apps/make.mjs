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

// Writes the projects of the small test apps of tests/system/app_script.test.mjs
// (EEZ Studio "applet" projects, master src/bb3-plus-shared.eez-project):
// - flow-error: the Error component throws right after the start
// - widget-error: the expression of a Text widget fails in every frame
// Build each with EEZ Studio (Build), the tests use the built .app files:
//   node tests/apps/make.mjs

import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const DIR = path.dirname(fileURLToPath(import.meta.url));

// stable ids, so a new run doesn't change the projects
function ids(seed) {
    let n = 0;
    return () => {
        const h = crypto.createHash("sha1").update(`${seed}-${n++}`).digest("hex");
        return `${h.slice(0, 8)}-${h.slice(8, 12)}-${h.slice(12, 16)}-${h.slice(16, 20)}-${h.slice(20, 32)}`;
    };
}

function project(name, makePage) {
    const id = ids(name);
    const style = useStyle => ({ isStateStyle: false, objID: id(), useStyle, conditionalStyles: [], childStyles: [] });
    const page = {
        objID: id(),
        components: [],
        connectionLines: [],
        localVariables: [],
        componentGroups: [],
        userProperties: [],
        name: "main",
        style: "ui_screen",
        left: 0,
        top: 0,
        width: 800,
        height: 480
    };
    makePage(page, id, style);
    return {
        objID: id(),
        settings: {
            objID: id(),
            general: {
                objID: id(),
                projectVersion: "v3",
                projectType: "applet",
                masterProject: "..\\..\\..\\src\\bb3-plus-shared.eez-project",
                extensions: [],
                imports: [],
                displayBorderRadius: 0,
                resourceFiles: [],
                hiddenWidgetLines: "dimmed",
                dimmedLinesOpacity: "20"
            },
            build: { objID: id(), configurations: [{ objID: id(), name: "Default" }], files: [] }
        },
        variables: { objID: id(), globalVariables: [], structures: [], enums: [] },
        actions: [],
        userPages: [page],
        userWidgets: [],
        styles: [],
        fonts: [],
        bitmaps: [],
        colors: [],
        themes: []
    };
}

function text(id, style, top, data) {
    return {
        objID: id(),
        type: "TextWidget",
        left: 24,
        top,
        width: 752,
        height: 48,
        customInputs: [],
        customOutputs: [],
        data,
        style: style("ui_text"),
        timeline: [],
        eventHandlers: []
    };
}

const apps = {
    "flow-error": project("flow-error", (page, id, style) => {
        page.components.push(text(id, style, 24, '"Flow error"'));
        const start = { objID: id(), type: "StartActionComponent", left: -400, top: 0, width: 87, height: 24, customInputs: [], customOutputs: [] };
        const error = {
            objID: id(),
            type: "ErrorActionComponent",
            left: -200,
            top: 0,
            width: 170,
            height: 55,
            customInputs: [],
            customOutputs: [],
            message: '"test error"'
        };
        page.components.push(start, error);
        page.connectionLines.push({ objID: id(), source: start.objID, output: "@seqout", target: error.objID, input: "@seqin" });
    }),
    "widget-error": project("widget-error", (page, id, style) => {
        page.components.push(text(id, style, 24, '"Widget error"'));
        // a d3 format, String.format of EEZ-GUI takes a printf format
        page.components.push(text(id, style, 96, 'String.format(".2f", 1.5)'));
    })
};

for (const [name, json] of Object.entries(apps)) {
    const dir = path.join(DIR, name);
    fs.mkdirSync(dir, { recursive: true });
    fs.writeFileSync(path.join(dir, `${name}.eez-project`), JSON.stringify(json, null, 2) + "\n");
    console.log(`${name}/${name}.eez-project`);
}
