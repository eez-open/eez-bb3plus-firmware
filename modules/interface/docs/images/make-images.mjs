/*
 * EEZ BB3+ module interface
 *
 * MIT License
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

// Makes the SVG pictures of module_firmware.md and module_protocol.md in this
// folder:
//
//   node make-images.mjs

import path from "node:path";
import { fileURLToPath } from "node:url";
import { Svg, C, area, curve, grid, write } from "./svg-lib.mjs";

const DIR = path.dirname(fileURLToPath(import.meta.url));

function title(svg, x, y, text, o = {}) {
    svg.text(x, y, text, { size: 14, weight: "bold", ...o });
}

// A rounded box with a bold heading and lines of text under it, centered
// vertically. o: fill, stroke, center, size (of the text), monoHeading,
// monoBody.
function card(svg, x, y, w, h, heading, body, o = {}) {
    svg.rect(x, y, w, h, { fill: o.fill || C.fill, stroke: o.stroke || C.border, rx: 6 });
    const size = o.size || 12;
    const lines = body ? body.split("\n").length : 0;
    const blockHeight = 13 + (lines ? 3 + lines * size * 1.3 : 0);
    const top = y + (h - blockHeight) / 2;
    const tx = o.center ? x + w / 2 : x + 10;
    const anchor = o.center ? "middle" : undefined;
    svg.text(tx, top + 11, heading, { size: 13, weight: "bold", anchor, mono: o.monoHeading });
    if (body) {
        svg.text(tx, top + 14 + size * 1.3, body, { size, color: C.muted, anchor, mono: o.monoBody });
    }
}

// The head of an arrow at x, y, pointing in the direction angle.
function arrowHead(svg, x, y, angle, color, size = 7) {
    const back = [x - size * Math.cos(angle), y - size * Math.sin(angle)];
    const side = size * 0.45;
    svg.polygon([
        [x, y],
        [back[0] + side * Math.sin(angle), back[1] - side * Math.cos(angle)],
        [back[0] - side * Math.sin(angle), back[1] + side * Math.cos(angle)],
    ], { fill: color });
}

// A line that holds each value until the next x: list [[x, y], ...], the
// last y until x1.
function steps(svg, list, x1, o) {
    const points = [];
    list.forEach(([x, y], i) => {
        if (i > 0) {
            points.push([x, list[i - 1][1]]);
        }
        points.push([x, y]);
    });
    points.push([x1, list[list.length - 1][1]]);
    svg.polyline(points, o);
}

// The same noise each time: -1 .. 1
function noiseSequence(count, seed = 1) {
    const values = [];
    let state = seed;
    for (let i = 0; i < count; i++) {
        state = (state * 1103515245 + 12345) % 2147483648;
        values.push((state / 2147483648) * 2 - 1);
    }
    return values;
}

const STROKE = {
    blue: "#9ebcec",
    green: "#9fd3ae",
    purple: "#c3aef0",
    orange: "#f2b98a",
    teal: "#8fd0d9",
    gray: "#c4ccd4",
};

////////////////////////////////////////////////////////////////////////////////
// module_firmware.md: How a module works

function moduleOverview() {
    const svg = new Svg(760, 292);

    // an application on a PC
    svg.box(16, 115, 100, 56, "Application\non a PC", { fill: C.grayFill, weight: "bold", size: 12 });
    svg.arrow(119, 143, 147, 143, { color: C.muted, both: true });
    svg.text(133, 133, "SCPI", { anchor: "middle", size: 11, color: C.muted });

    // BB3+
    svg.rect(150, 26, 220, 240, { fill: "#f4f8fe", stroke: STROKE.blue, rx: 10 });
    title(svg, 166, 50, "BB3+");
    const bb3 = [
        ["GUI pages", "shows yours, runs their flows"],
        ["Module fields", "keeps a copy of yours"],
        ["SCPI commands", "offers yours to applications"],
        ["Streams, traces", "YT graphs, data logging, charts"],
    ];
    bb3.forEach(([heading, body], i) => card(svg, 164, 64 + i * 49, 192, 42, heading, body, { fill: "#ffffff", stroke: STROKE.blue, size: 11 }));

    // the link
    svg.arrow(374, 122, 476, 122, { color: C.text });
    svg.arrow(476, 140, 374, 140, { color: C.text });
    svg.text(425, 110, "frames", { anchor: "middle", size: 12, weight: "bold" });
    svg.text(425, 160, "SPI, USB CDC\nor a function call\nin the simulator", { anchor: "middle", size: 11, color: C.muted });
    svg.arrow(374, 236, 476, 236, { color: C.orange });
    svg.text(425, 226, "sync line", { anchor: "middle", size: 11, color: C.orange });

    // the module
    svg.rect(480, 26, 262, 240, { fill: "#f8f5fe", stroke: STROKE.purple, rx: 10 });
    title(svg, 496, 50, "Your module");
    const layers = [
        ["Shared runtime", "frames, SCPI, sync, streams, traces", C.greenFill, STROKE.green],
        ["Generated by Studio", "assets, fields, SCPI dispatch", C.blueFill, STROKE.blue],
        ["Your code", "applies fields, SCPI handlers, logic", C.purpleFill, STROKE.purple],
        ["Your drivers", "the hardware of the module", C.grayFill, STROKE.gray],
    ];
    layers.forEach(([heading, body, fill, stroke], i) => card(svg, 494, 64 + i * 49, 234, 42, heading, body, { fill, stroke, size: 11 }));
    return svg;
}

function dataExchange() {
    const svg = new Svg(760, 300);
    const bb3 = { x: 160, w: 40 };
    const mod = { x: 560, w: 40 };
    const x0 = bb3.x + bb3.w + 6;
    const x1 = mod.x - 6;

    svg.rect(bb3.x, 44, bb3.w, 236, { fill: C.blueFill, stroke: STROKE.blue, rx: 6 });
    svg.rect(mod.x, 44, mod.w, 236, { fill: C.purpleFill, stroke: STROKE.purple, rx: 6 });
    svg.text(bb3.x + bb3.w / 2, 34, "BB3+", { anchor: "middle", weight: "bold" });
    svg.text(mod.x + mod.w / 2, 34, "Module", { anchor: "middle", weight: "bold" });
    svg.text(bb3.x - 10, 34, "used by", { anchor: "end", size: 11, color: C.muted });
    svg.text(mod.x + mod.w + 10, 34, "on the module", { size: 11, color: C.muted });

    const lanes = [
        { y: 84, name: "Module fields", text: "both ways: the fields that changed", left: "pages, flows,\nprofiles", right: "module_fields,\non_field_set", mono: true },
        { y: 140, name: "SCPI commands", text: "a request, then its response", left: "applications,\nBB3+ itself", right: "your SCPI\nhandlers" },
        { y: 196, name: "Sample streams", text: "every reading, all the time", left: "YT graphs,\ndata logging", right: "your readings" },
        { y: 252, name: "Traces", text: "a capture, when it is ready", left: "ScopeChart", right: "bb3_traces_send", mono: true },
    ];
    for (const lane of lanes) {
        svg.text(x0 + 8, lane.y - 14, lane.name, { size: 12, weight: "bold" });
        svg.text(x1 - 8, lane.y - 14, lane.text, { anchor: "end", size: 11, color: C.muted });
        svg.text(bb3.x - 10, lane.y, lane.left, { anchor: "end", baseline: "middle", size: 12 });
        svg.text(mod.x + mod.w + 10, lane.y, lane.right, { baseline: "middle", size: 12, mono: lane.mono });
    }

    // fields: both ways
    svg.arrow(x0, lanes[0].y, x1, lanes[0].y, { color: C.text, both: true });
    // SCPI: the request and the response
    svg.arrow(x0, lanes[1].y - 2, x1, lanes[1].y - 2, { color: C.text });
    svg.arrow(x1, lanes[1].y + 8, x0, lanes[1].y + 8, { color: C.muted });
    // streams: many samples
    svg.arrow(x1, lanes[2].y, x0, lanes[2].y, { color: C.text });
    for (let x = x0 + 26; x < x1 - 10; x += 11) {
        svg.circle(x, lanes[2].y, 2.4, { fill: C.blue });
    }
    // traces: one capture
    svg.arrow(x1, lanes[3].y, x0, lanes[3].y, { color: C.text });
    const box = { x: 352, y: lanes[3].y - 13, w: 56, h: 26 };
    svg.rect(box.x, box.y, box.w, box.h, { fill: C.screen, rx: 3 });
    const a = area(box.x + 4, box.y + 4, box.w - 8, box.h - 8, 0, 1, -1.1, 1.1);
    svg.polyline(curve(a, t => Math.sin(4 * Math.PI * t), 0, 1, 60), { color: C.ch1, width: 1.5 });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// module_firmware.md: GUI pages

function slotViews() {
    const svg = new Svg(760, 286);
    const s = 0.28;
    const W = 800 * s;
    const H = 480 * s;
    const bar = 39 * s;
    const y0 = 44;

    const screen = (x0, places) => {
        svg.rect(x0, y0, W, H, { fill: "#ffffff", stroke: C.axis });
        svg.rect(x0, y0, W, bar, { fill: "#c9d1d9" });
        places.forEach(([x, y, w, h, label]) => {
            svg.rect(x0 + x * s + 1, y0 + y * s + 1, w * s - 2, h * s - 2, { fill: C.blueFill, stroke: STROKE.blue, rx: 2 });
            svg.text(x0 + (x + w / 2) * s, y0 + (y + h / 2) * s, label, { anchor: "middle", baseline: "middle", size: 11, color: C.muted });
        });
    };
    const labels = (x0, lines) => {
        svg.text(x0, y0 + H + 22, lines[0], { size: 13, weight: "bold" });
        svg.text(x0, y0 + H + 40, lines[1], { size: 12, mono: true });
        svg.text(x0, y0 + H + 58, lines[2], { size: 11, color: C.muted });
        svg.text(x0, y0 + H + 74, lines[3], { size: 11, color: C.muted });
    };

    const xs = [24, 268, 512];
    screen(xs[0], [[0, 39, 266, 441, "slot 1"], [266, 39, 268, 441, "slot 2"], [534, 39, 266, 441, "slot 3"]]);
    labels(xs[0], ["Vertical layouts", "slot_view_vert  266 × 441", "266 × 480 without the bar", "399 wide in two columns"]);
    screen(xs[1], [[0, 39, 800, 146, "slot 1"], [0, 185, 800, 147, "slot 2"], [0, 332, 800, 148, "slot 3"]]);
    labels(xs[1], ["Horizontal layouts", "slot_view_horz  800 × 146", "800 × 159 without the bar", "800 × 220 in two rows (239)"]);
    screen(xs[2], [[0, 39, 800, 441, "slot 1"]]);
    labels(xs[2], ["Max layout", "slot_view_max  800 × 441", "800 × 480 without the bar", "optional, else slot_view_vert"]);

    svg.text(xs[0] + 34, 22, "the notifications bar, 39 px high", { size: 11, color: C.muted });
    svg.arrow(xs[0] + 30, 20, xs[0] + 12, y0 + bar / 2, { color: C.muted, width: 1 });
    svg.text(380, 278, "The places on the 800 × 480 display, in pixels. BB3+ resizes a page to its place.", { anchor: "middle", size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// module_firmware.md: Status and events

function statusRegisters() {
    const svg = new Svg(760, 290);
    const X = ms => 160 + ms * 1.12;
    const rows = [
        { name: "condition bit", text: "the state now", high: 56, low: 86, list: [[0, 0], [130, 1], [172, 0]] },
        { name: "event bit", text: "latched when it goes 0 → 1", high: 136, low: 166, list: [[0, 0], [130, 1], [200, 0]] },
    ];

    for (let ms = 0; ms <= 500; ms += 100) {
        const read = ms == 200;
        svg.line(X(ms), 36, X(ms), 186, { color: read ? C.orange : C.axis, dash: "4 3", width: read ? 1.5 : 1 });
        svg.text(X(ms), 202, `${ms} ms`, { anchor: "middle", size: 11, color: C.muted });
        svg.text(X(ms), 30, "poll", { anchor: "middle", size: 11, color: read ? C.orange : C.muted, weight: read ? "bold" : undefined });
    }
    for (const row of rows) {
        svg.text(24, row.high + 12, row.name, { size: 12, weight: "bold" });
        svg.text(24, row.high + 28, row.text, { size: 11, color: C.muted });
        steps(svg, row.list.map(([ms, v]) => [X(ms), v ? row.high : row.low]), X(500), { color: C.blue, width: 2.2 });
    }
    svg.text(X(151), 110, "between two polls", { anchor: "middle", size: 11, color: C.muted });
    svg.circle(X(200), rows[1].high, 5, { stroke: C.orange, width: 2, fill: "#ffffff" });

    svg.text(40, 236, "The poll at 200 ms finds the event bit: *STB? has the OPER bit, and STAT:INST:ISUM? returns", { size: 12, color: C.text });
    svg.text(40, 254, "the condition 0 and the event 1, and clears the event. Without the event bit this change would be lost.", { size: 12, color: C.text });
    svg.text(40, 276, "BB3_OPER_CC, for example: a short constant current between two polls.", { size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// module_firmware.md: Sample streams

function streams() {
    const svg = new Svg(760, 326);
    const count = 48;
    const x0 = 200;
    const step = 11.2;
    const X = i => x0 + i * step;
    const noise = noiseSequence(count, 5);
    const value = i => 0.7 * Math.sin((2 * Math.PI * i) / 40 + 0.4) + 0.3 * noise[i];
    const rowLabel = (y, name, text) => {
        svg.text(24, y - 4, name, { size: 12, weight: "bold" });
        svg.text(24, y + 12, text, { size: 11, color: C.muted });
    };

    // the readings
    const y1 = 70;
    rowLabel(y1, "Readings", "every ADC conversion");
    for (let i = 0; i < count; i++) {
        svg.circle(X(i), y1 - 22 * value(i), 2.8, { fill: C.blue });
    }
    for (let i = 0; i < count; i += 8) {
        svg.text(X(i), y1 + 40, i == 0 ? "0" : `${i}`, { anchor: "middle", size: 10, color: C.muted });
    }
    svg.text(X(0) - 8, y1 + 40, "reading", { anchor: "end", size: 10, color: C.muted });

    // the frames
    const y2 = 142;
    rowLabel(y2 + 15, "Frames", "FIELD_SAMPLES: the readings\nnot sent yet");
    const chunks = [[0, 13], [14, 25], [26, 40], [41, 47]];
    chunks.forEach(([first, last], i) => {
        svg.box(X(first) - step / 2 + 1, y2, (last - first + 1) * step - 2, 30, `${i == 0 ? "readings " : ""}${first}–${last}`, { fill: C.blueFill, stroke: STROKE.blue, size: 11 });
    });

    // BB3+
    const y3 = 236;
    rowLabel(y3, "BB3+: YT values", "the average over each\nYT period");
    const period = 8;
    for (let i = 0; i < count; i++) {
        svg.circle(X(i), y3 - 22 * value(i), 2, { fill: "#b9cff2" });
    }
    for (let k = 0; k < count / period; k++) {
        let sum = 0;
        for (let i = k * period; i < (k + 1) * period; i++) {
            sum += value(i);
        }
        const y = y3 - 22 * (sum / period);
        svg.line(X(k * period) - step / 2, y, X((k + 1) * period) - step / 2, y, { color: C.orange, width: 3 });
        if (k > 0) {
            svg.line(X(k * period) - step / 2, y3 - 34, X(k * period) - step / 2, y3 + 34, { color: C.grid });
        }
    }
    svg.dim(X(period) - step / 2, X(2 * period) - step / 2, y3 + 44, "", { color: C.muted });
    svg.text(X(2 * period) - step / 2 + 8, y3 + 48, "one YT period, here 8 readings", { size: 11, color: C.muted });

    svg.text(24, 312, "BB3+ converts each raw sample (offset + scale × raw) and averages the samples over the period of the YT graph or of data logging.", { size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// module_firmware.md: Traces

function tracePoints() {
    const svg = new Svg(760, 350);
    const g = { x: 76, y: 40, w: 400, h: 256 };
    const n = 41;
    grid(svg, g.x, g.y, g.w, g.h, 10, 8, { ticks: false });
    const a = area(g.x, g.y, g.w, g.h, 0, n - 1, -4000, 4000);
    const noise = noiseSequence(2 * n, 11);
    const firstEmpty = 34;

    svg.rect(a.X(firstEmpty - 0.5), g.y + 1, g.x + g.w - a.X(firstEmpty - 0.5) - 1, g.h - 2, { fill: "#eef1f4" });
    svg.text((a.X(firstEmpty - 0.5) + g.x + g.w) / 2, g.y + 24, "no data:\nmin > max", { anchor: "middle", size: 11, color: C.muted });

    for (let i = 0; i < firstEmpty; i++) {
        const c = 2500 * Math.sin((2 * Math.PI * i) / 26);
        const spread = 160 + 120 * Math.abs(noise[2 * i]);
        let max = c + spread;
        const min = c - spread;
        if (i == 17) {
            max = c + 3400;
        }
        svg.line(a.X(i), a.Y(min), a.X(i), a.Y(max), { color: C.blue, width: 3.2, cap: "round" });
    }
    svg.text(a.X(17) + 8, a.Y(2500 * Math.sin((2 * Math.PI * 17) / 26) + 3400) + 4, "a spike", { size: 11, color: C.blue, halo: true });

    // the units
    for (const [v, label] of [[4000, "4000"], [1000, "1000"], [0, "0"], [-4000, "−4000"]]) {
        svg.text(g.x - 6, a.Y(v), label, { anchor: "end", baseline: "middle", size: 11, color: C.muted });
    }
    svg.dimV(g.x + g.w + 14, a.Y(1000), a.Y(0), "1000:\none division", { size: 11 });
    svg.text(g.x + g.w + 22, a.Y(0) + 34, "0: the middle,\npositive is up", { size: 11, color: C.muted });
    svg.text(g.x, g.y + g.h + 18, "point 0: the left edge", { size: 11, color: C.muted });
    svg.text(g.x + g.w, g.y + g.h + 18, "point 40: the right edge", { anchor: "end", size: 11, color: C.muted });
    svg.text(g.x, g.y + g.h + 42, "41 points here: 4 for each division and one more for the right edge (module-demo-scope: 601).", { size: 12, color: C.muted });

    // one point up close
    title(svg, 584, 52, "One point", { size: 13 });
    const zx = 640;
    const zy = 160;
    // the y of 14 samples, one of them a spike
    const ys = noiseSequence(14, 4).map((v, k) => zy + 36 * v - (k == 9 ? 52 : 0));
    ys.forEach((y, k) => svg.circle(zx - 26 + k * 4, y, 2.4, { fill: "#a8c2ea" }));
    const hi = Math.min(...ys);
    const lo = Math.max(...ys);
    svg.line(zx + 36, hi, zx + 36, lo, { color: C.blue, width: 5, cap: "round" });
    svg.line(zx - 30, hi, zx + 30, hi, { color: C.grid, dash: "2 2" });
    svg.line(zx - 30, lo, zx + 30, lo, { color: C.grid, dash: "2 2" });
    svg.text(zx + 46, hi + 4, "max", { size: 11, color: C.text });
    svg.text(zx + 46, lo + 4, "min", { size: 11, color: C.text });
    svg.text(584, 236, "the samples it covers (dots)\nbecome one line from their\nmin to their max", { size: 11, color: C.muted });
    return svg;
}

function traceDoubleBuffer() {
    const svg = new Svg(760, 262);
    const rows = [
        { name: "buffer 0", y: 56 },
        { name: "buffer 1", y: 104 },
    ];
    const fill = (row, x0, x1, label) => svg.box(x0 + 1, rows[row].y, x1 - x0 - 2, 34, label, { fill: C.purpleFill, stroke: STROKE.purple, size: 11 });
    const send = (row, x0, x1, label) => svg.box(x0 + 1, rows[row].y, x1 - x0 - 2, 34, label, { fill: C.blueFill, stroke: STROKE.blue, size: 11 });
    const wait = (row, x0, x1) => svg.rect(x0 + 1, rows[row].y + 8, x1 - x0 - 2, 18, { fill: "#f1f3f5", stroke: C.border, rx: 3, dash: "3 2" });

    for (const row of rows) {
        svg.text(24, row.y + 22, row.name, { size: 12, weight: "bold" });
    }
    fill(0, 140, 262, "you fill: capture 1");
    send(0, 262, 432, "the runtime sends: 1");
    fill(0, 432, 572, "you fill: capture 3");
    wait(0, 572, 602);
    send(0, 602, 740, "the runtime sends: 3");
    fill(1, 262, 408, "you fill: capture 2");
    wait(1, 408, 432);
    send(1, 432, 602, "the runtime sends: 2");
    fill(1, 602, 740, "you fill: capture 4");

    for (const x of [262, 432, 602]) {
        svg.line(x, 36, x, 190, { color: C.orange, dash: "4 3" });
        svg.text(x, 30, "bb3_traces_send", { anchor: "middle", size: 10, color: C.orange, mono: true });
    }

    // the frames
    svg.text(24, 172, "frames", { size: 12, weight: "bold" });
    for (let x = 264; x < 736; x += 13) {
        svg.rect(x, 160, 10, 16, { fill: C.blueFill, stroke: STROKE.blue, rx: 2 });
    }
    svg.text(264, 200, "TRACE_DATA records in the frames: the runtime reads the points from the buffer being sent", { size: 11, color: C.muted });

    svg.rect(140, 222, 14, 12, { fill: "#f1f3f5", stroke: C.border, dash: "3 2" });
    svg.text(160, 232, "the capture is ready, the other buffer is still being sent: it waits", { size: 11, color: C.muted });
    svg.text(24, 252, "Keep two sets of buffers: fill one while the runtime sends the other. bb3_traces_is_sending() is true while it sends.", { size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// module_firmware.md: Running in the simulator

function firmwareLayers() {
    const svg = new Svg(760, 340);
    const left = { x: 24, w: 344 };
    const right = { x: 392, w: 344 };
    const full = { x: 24, w: 712 };

    svg.text(left.x, 30, "On the board", { size: 13, weight: "bold" });
    svg.text(left.x + 98, 30, "DCP405+, MIO168+", { size: 11, color: C.muted });
    svg.text(right.x, 30, "In the simulator", { size: 13, weight: "bold" });
    svg.text(right.x + 116, 30, "a shared library", { size: 11, color: C.muted });

    const shared = [
        ["src", "the module logic, protocol.c, scpi.c, ...", C.purpleFill, STROKE.purple],
        ["Generated by Studio", "module_fields.c, module_scpi.c, module_assets.c", C.blueFill, STROKE.blue],
        ["modules/interface", "bb3-module.c: the runtime", C.greenFill, STROKE.green],
    ];
    const sharedWidth = 590;
    shared.forEach(([heading, body, fill, stroke], i) => {
        card(svg, full.x, 42 + i * 46, sharedWidth, 40, heading, body, { fill, stroke, size: 11 });
    });
    // a bracket around the three
    const bx = full.x + sharedWidth + 12;
    svg.polyline([[bx, 44], [bx + 8, 44], [bx + 8, 42 + 2 * 46 + 38], [bx, 42 + 2 * 46 + 38]], { color: C.muted, width: 1.2 });
    svg.text(bx + 16, 42 + 69, "the same code\non the board and\nin the simulator", { baseline: "middle", size: 11, color: C.muted });

    // the boundary
    const by = 196;
    svg.line(full.x, by, full.x + full.w, by, { color: C.red, width: 2, dash: "6 4" });
    svg.text(full.x + 4, by - 6, "src/hw.h", { size: 12, color: C.red, weight: "bold", mono: true });
    svg.text(full.x + 76, by - 6, "the functions the code calls to reach the hardware", { size: 11, color: C.red });

    card(svg, left.x, 208, left.w, 62, "src/hw", "the drivers: ADC, DAC, pins, the SPI DMA, IRQ\nboard_init, board_tick: module_init, module_tick", { fill: C.grayFill, stroke: STROKE.gray, size: 11, monoHeading: true });
    card(svg, right.x, 208, right.w, 62, "src/simulator/hw_sim.c", "simulated hardware, the SIMUlator commands\ninit, transmit: module_init, module_tick", { fill: C.orangeFill, stroke: STROKE.orange, size: 11, monoHeading: true });
    card(svg, left.x, 278, left.w, 46, "spi_link", "frames over the SPI of the slot", { fill: "#ffffff", stroke: C.border, size: 11, monoHeading: true });
    card(svg, right.x, 278, right.w, 46, "sim_link", "the simulator calls transmit() for each exchange", { fill: "#ffffff", stroke: C.border, size: 11, monoHeading: true });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// module_protocol.md: Channels

function channelNumbers() {
    const svg = new Svg(760, 272);
    const x0 = 196;
    const cw = 45;
    const types = [
        ["DIN", 1, C.blueFill], ["DOUT", 2, C.tealFill],
        ["AIN", 3, C.greenFill], ["AIN", 3, C.greenFill], ["AIN", 3, C.greenFill], ["AIN", 3, C.greenFill],
        ["AOUT", 4, C.orangeFill], ["AOUT", 4, C.orangeFill], ["AOUT", 4, C.orangeFill], ["AOUT", 4, C.orangeFill],
        ["PWM", 5, C.purpleFill], ["PWM", 5, C.purpleFill],
    ];
    title(svg, 24, 30, "MIO168+ in slot 3", { size: 13 });
    const rows = [
        { y: 44, label: "SYST:CHAN:CAT?", mono: true, value: (t, i) => `${t[1]}` },
        { y: 74, label: "module channel index", value: (t, i) => `${i}` },
        { y: 104, label: "channel type", value: t => t[0] },
        { y: 134, label: "the application writes", value: (t, i) => `(@3${String(i + 1).padStart(2, "0")})`, small: true },
    ];
    for (const row of rows) {
        svg.text(24, row.y + 18, row.label, { size: 12, mono: row.mono, color: row.mono ? C.text : C.muted });
        types.forEach((t, i) => {
            svg.box(x0 + i * cw, row.y, cw - 3, 26, row.value(t, i), { fill: row.y == 104 ? t[2] : "#ffffff", stroke: C.border, size: row.small ? 11 : 12, mono: row.y != 104, rx: 3 });
        });
    }
    // channel 6 as the example
    svg.rect(x0 + 6 * cw - 3, 40, cw + 3, 124, { stroke: C.orange, width: 2, rx: 5 });
    svg.text(x0 + 6.5 * cw, 184, "(@307): slot 3, then the module channel index 6 + 1 in two digits", { anchor: "middle", size: 12, color: C.orange });

    title(svg, 24, 222, "DCP405+ in slot 1", { size: 13 });
    svg.text(24, 244, "SYST:CHAN:CAT? answers 0: one power channel, module channel index 0. The application writes CH1", { size: 12, color: C.muted });
    svg.text(24, 262, "or (@101). BB3+ numbers the power channels CH1, CH2 and so on, in the order of the slots.", { size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// module_protocol.md: Trigger

function triggerRamp() {
    const svg = new Svg(760, 336);
    // before the pulse not to scale, from the pulse on 1 s is 160 px
    const tx = 330;
    const T = t => tx + t * 160;

    // what BB3+ sends
    svg.text(24, 52, "BB3+ to the module", { size: 12, weight: "bold" });
    const commands = [
        [176, "INIT"],
        [228, "TRIG:STAT?"],
        [288, "*TRG"],
    ];
    for (const [x, label] of commands) {
        svg.line(x, 60, x, 72, { color: C.text });
        svg.text(x, 54, label, { anchor: "middle", size: 11, mono: true });
    }
    svg.text(228, 86, "→ 1", { anchor: "middle", size: 11, mono: true, color: C.muted });
    for (let t = 0.05; t < 2; t += 0.01) {
        svg.line(T(t), 64, T(t), 72, { color: "#b9cff2", width: 1 });
    }
    svg.text(T(1), 54, "TRIG:STAT? every 10 ms → 2", { anchor: "middle", size: 11, mono: true });
    svg.line(T(2.01), 60, T(2.01), 72, { color: C.text });
    svg.text(T(2.01) + 4, 54, "→ 3", { size: 11, mono: true });

    // the states
    const sy = 100;
    svg.text(24, sy + 18, "trigger state", { size: 12, weight: "bold" });
    const states = [
        [150, 176, "", C.grayFill],
        [176, tx, "INITIATED", C.yellowFill],
        [tx, T(2), "EXECUTING", C.greenFill],
        [T(2), 740, "FINISHED", C.blueFill],
    ];
    for (const [x0, x1, label, fill] of states) {
        svg.box(x0, sy, x1 - x0, 26, label, { fill, stroke: "#ffffff", rx: 0, size: 11 });
    }
    svg.text(163, sy + 40, "IDLE", { anchor: "middle", size: 10, color: C.muted });

    // the sync pulse
    svg.line(tx, 40, tx, 284, { color: C.orange, width: 1.5 });
    svg.text(tx - 6, 156, "sync pulse", { anchor: "end", size: 11, color: C.orange, weight: "bold" });

    // the output
    const a = area(150, 170, 590, 110, 0, 1, 0, 10);
    svg.text(24, 200, "output voltage", { size: 12, weight: "bold" });
    svg.line(150, a.Y(0), 740, a.Y(0), { color: C.grid });
    svg.line(150, a.Y(10), 740, a.Y(10), { color: C.grid });
    svg.text(146, a.Y(0), "0 V", { anchor: "end", baseline: "middle", size: 11, color: C.muted });
    svg.text(146, a.Y(10), "10 V", { anchor: "end", baseline: "middle", size: 11, color: C.muted });
    svg.polyline([[150, a.Y(0)], [tx, a.Y(0)], [T(2), a.Y(10)], [740, a.Y(10)]], { color: C.blue, width: 2.5 });
    for (const [t, v] of [[0.352, 1.76], [1.359, 6.795], [2.35, 10]]) {
        svg.circle(T(t), a.Y(v), 4, { fill: C.orange });
        if (v == 10) {
            svg.text(T(t), a.Y(v) + 20, `MEAS:VOLT? ${v}`, { anchor: "end", size: 11, mono: true });
        } else {
            svg.text(T(t) + 8, a.Y(v) + 4, `MEAS:VOLT? ${v}`, { size: 11, mono: true });
        }
    }
    svg.text(T(0), a.Y(0) + 18, "0 s", { anchor: "middle", size: 11, color: C.muted });
    svg.text(T(1), a.Y(0) + 18, "1 s", { anchor: "middle", size: 11, color: C.muted });
    svg.text(T(2), a.Y(0) + 18, "2 s", { anchor: "middle", size: 11, color: C.muted });
    svg.text(240, a.Y(0) + 18, "not to scale", { anchor: "middle", size: 11, color: C.muted, italic: true });
    svg.text(24, 328, "VOLT:TRIG 10, VOLT:RAMP:DUR 2, the trigger source IMMediate: the ramp starts at the sync pulse after *TRG.", { size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// module_protocol.md: Lists

function listSteps() {
    const svg = new Svg(760, 402);
    const a = area(96, 40, 600, 170, 0, 4.6, 0, 4.6);
    const values = [1, 2, 3, 4, 1, 2, 3, 4];
    svg.line(a.X(0), a.Y(0), a.X(4.6), a.Y(0), { color: C.axis });
    for (const v of [1, 2, 3, 4]) {
        svg.line(a.X(0), a.Y(v), a.X(4.6), a.Y(v), { color: C.grid, dash: "2 3" });
        svg.text(a.X(0) - 6, a.Y(v), `${v} V`, { anchor: "end", baseline: "middle", size: 11, color: C.muted });
    }
    steps(svg, values.map((v, i) => [a.X(i * 0.5), a.Y(v)]).concat([[a.X(4), a.Y(0)]]), a.X(4.6), { color: C.blue, width: 2.5 });
    svg.line(a.X(0), a.Y(0) + 4, a.X(0), a.Y(4.4), { color: C.orange, width: 1.5 });
    svg.text(a.X(0) + 4, a.Y(4.4) + 2, "*TRG, sync pulse", { size: 11, color: C.orange });
    svg.text(a.X(4) + 10, a.Y(2.6), "after step 7: the exit\ncondition OFF disables\nthe output", { size: 11, color: C.text });

    // at step 5, the label above the steps with a line down to it
    svg.circle(a.X(2.75), a.Y(2), 4.5, { fill: C.orange });
    svg.line(a.X(2.75), a.Y(4.25) + 6, a.X(2.75), a.Y(2) - 6, { color: C.orange, width: 1 });
    svg.text(a.X(2.75), a.Y(4.25), "LIST:BUFF:STAT? → 5,4,0,0", { anchor: "middle", size: 11, mono: true });

    // the step, point and pass numbers
    for (let i = 0; i < 8; i++) {
        const cx = a.X(i * 0.5 + 0.25);
        svg.text(cx, a.Y(0) + 18, `step ${i}`, { anchor: "middle", size: 11 });
        svg.text(cx, a.Y(0) + 34, `point ${(i % 4) + 1}`, { anchor: "middle", size: 11, color: C.muted });
    }
    svg.dim(a.X(0), a.X(2), a.Y(0) + 48, "", { color: C.muted });
    svg.dim(a.X(2), a.X(4), a.Y(0) + 48, "", { color: C.muted });
    svg.text(a.X(1), a.Y(0) + 66, "pass 1", { anchor: "middle", size: 11, color: C.muted });
    svg.text(a.X(3), a.Y(0) + 66, "pass 2 (LIST:COUN 2)", { anchor: "middle", size: 11, color: C.muted });

    // the buffer of the module
    const by = 316;
    svg.text(24, by - 10, "The buffer of the module: 16 steps, 4 used", { size: 12, weight: "bold" });
    const cw = 40;
    for (let i = 0; i < 16; i++) {
        const used = i < 4;
        svg.box(24 + i * cw, by, cw - 4, 30, used ? `${i + 1} V` : "", { fill: used ? C.blueFill : "#ffffff", stroke: used ? STROKE.blue : C.border, size: 11, rx: 3 });
    }
    // the loop over the 4 steps
    const xa = 24 + 3 * cw + (cw - 4) / 2;
    const xb = 24 + (cw - 4) / 2;
    svg.path(`M${xa} ${by + 32} C${xa} ${by + 62} ${xb} ${by + 62} ${xb} ${by + 38}`, { color: C.blue, width: 1.5 });
    arrowHead(svg, xb, by + 33, -Math.PI / 2, C.blue);
    svg.text(24 + 4 * cw + 8, by + 54, "LIST:BUFF:DEF 8,1,1,1,4,1,4: 8 steps, the cyclic length 4. The module loops over the 4 steps.", { size: 11, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// module_protocol.md: Function generator

function waveformShapes() {
    const svg = new Svg(760, 336);
    const shape = (name, p) => {
        switch (name) {
            case "SIN": return Math.sin(2 * Math.PI * p);
            case "HALF": return p < 0.5 ? 2 * Math.sin(2 * Math.PI * p) : 0;
            case "FULL": return 2 * Math.sin(Math.PI * p);
            case "TRI": return p < 0.25 ? 4 * p : p < 0.75 ? 2 - 4 * p : 4 * p - 4;
            case "SQU": return p < 0.5 ? 1 : -1;
            case "PULS": return 100 * p < 25 ? 1 : -1;
            case "SAWT": return -1 + 2 * p;
        }
        return 0;
    };
    const panels = [
        ["DC", "a constant level", "the level is the amplitude"],
        ["SIN", "sine", "offset ± amplitude / 2"],
        ["HALF", "half-wave rectified", "offset to offset + amplitude"],
        ["FULL", "full-wave rectified", "offset to offset + amplitude"],
        ["TRI", "triangle", "offset ± amplitude / 2"],
        ["SQU", "square", "offset ± amplitude / 2"],
        ["PULS", "pulse, duty 25 %", "offset ± amplitude / 2"],
        ["SAWT", "sawtooth", "offset ± amplitude / 2"],
    ];
    const pw = 164;
    const ph = 92;
    panels.forEach(([name, text, range], i) => {
        const x = 24 + (i % 4) * (pw + 16);
        const y = i < 4 ? 46 : 202;
        svg.text(x, y - 10, name, { size: 13, weight: "bold" });
        svg.text(x + 44, y - 10, text, { size: 11, color: C.muted });
        svg.rect(x, y, pw, ph, { stroke: C.border, fill: "#ffffff" });
        const a = area(x + 6, y + 6, pw - 12, ph - 12, 0, 2, -1.25, 2.25);
        svg.line(a.X(0), a.Y(0), a.X(2), a.Y(0), { color: C.orange, dash: "4 3" });
        if (name == "DC") {
            svg.polyline([[a.X(0), a.Y(1.6)], [a.X(2), a.Y(1.6)]], { color: C.blue, width: 2 });
        } else {
            const points = [];
            for (let k = 0; k <= 800; k++) {
                const t = (2 * k) / 800;
                points.push([a.X(t), a.Y(shape(name, t - Math.floor(t)))]);
            }
            svg.polyline(points, { color: C.blue, width: 2 });
        }
        svg.text(x, y + ph + 16, range, { size: 11, color: C.muted });
    });
    svg.text(24, 328, "Two periods from the trigger start. The dashed line is the offset. value = offset + amplitude × shape / 2 (bb3-waveform.c).", { size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// module_protocol.md: Links

function spiExchange() {
    const svg = new Svg(760, 336);
    const prepare = 80;
    const notice = 12;
    const transfer = 92;
    const period = prepare + notice + transfer;
    const starts = [150, 150 + period, 150 + 2 * period];
    const rows = { module: 44, irq: 106, toModule: 156, toBB3: 194 };

    svg.text(24, rows.module + 17, "module", { size: 12, weight: "bold" });
    svg.text(24, rows.irq + 4, "IRQ line", { size: 12, weight: "bold" });
    svg.text(24, rows.irq + 20, "from the module", { size: 11, color: C.muted });
    svg.text(24, rows.toModule + 17, "BB3+ → module", { size: 12, weight: "bold" });
    svg.text(24, rows.toBB3 + 17, "module → BB3+", { size: 12, weight: "bold" });

    const irq = [[150, rows.irq - 8]];
    starts.forEach((s, k) => {
        const t0 = s + prepare + notice;
        const t1 = t0 + transfer;
        svg.box(s + 1, rows.module, prepare - 2, 26, k == 0 ? "prepares" : "processes,\nprepares", { fill: C.purpleFill, stroke: STROKE.purple, size: 10 });
        irq.push([s + prepare, rows.irq + 12], [t1, rows.irq - 8]);
        svg.box(t0, rows.toModule, transfer, 26, k == 0 ? "SCPI_REQUEST" : "frame", { fill: k == 0 ? C.orangeFill : C.blueFill, stroke: k == 0 ? C.orange : STROKE.blue, size: 11 });
        svg.box(t0, rows.toBB3, transfer, 26, k == 1 ? "SCPI_RESPONSE" : "frame", { fill: k == 1 ? C.orangeFill : C.blueFill, stroke: k == 1 ? C.orange : STROKE.blue, size: 11 });
        svg.text(t0 + transfer / 2, rows.toBB3 + 44, `exchange ${k + 1}`, { anchor: "middle", size: 11, color: C.muted });
        // the step numbers
        const badge = (x, y, number) => {
            svg.circle(x, y, 8, { fill: C.text });
            svg.text(x, y, `${number}`, { anchor: "middle", baseline: "middle", size: 10, weight: "bold", color: "#ffffff" });
        };
        if (k == 0) {
            badge(s + prepare, rows.irq + 30, 1);
            badge(t0 - 14, rows.toModule + 13, 2);
            badge(t1, rows.irq + 30, 3);
        }
    });
    const end = starts[2] + period;
    svg.box(end + 1, rows.module, 740 - end - 2, 26, "", { fill: C.purpleFill, stroke: STROKE.purple });
    steps(svg, irq, 740, { color: C.blue, width: 2 });
    svg.text(146, rows.irq - 8, "high", { anchor: "end", baseline: "middle", size: 10, color: C.muted });
    svg.text(146, rows.irq + 12, "low", { anchor: "end", baseline: "middle", size: 10, color: C.muted });

    // the request and its response
    const r0 = starts[0] + prepare + notice + transfer;
    const r1 = starts[1] + prepare + notice;
    svg.path(`M${r0 - 8} ${rows.toModule + 13} C${r0 + 30} ${rows.toModule + 13} ${r1 - 30} ${rows.toBB3 + 13} ${r1 - 4} ${rows.toBB3 + 13}`, { color: C.orange, width: 1.5 });
    arrowHead(svg, r1, rows.toBB3 + 13, 0, C.orange);

    svg.text(24, 272, "1  The module prepares a frame, starts the SPI DMA and pulls IRQ low.", { size: 12 });
    svg.text(24, 290, "2  BB3+ sees IRQ low and starts the transfer: 1024 bytes and a CRC-8, in both directions at once.", { size: 12 });
    svg.text(24, 308, "3  The module sets IRQ high and processes the received frame. Its reply goes in the next exchange.", { size: 12 });
    svg.text(24, 326, "BB3+ waits at most 100 ms for IRQ low.", { size: 12, color: C.muted });
    return svg;
}

function slotDetection() {
    const svg = new Svg(760, 268);
    const side = (x0, withModule) => {
        title(svg, x0, 30, withModule ? "A module in the slot" : "An empty slot", { size: 13 });
        const node = { x: x0 + 80, y: 140 };
        const edge = x0 + 190;
        // BB3+ and the slot
        svg.text(x0 + 4, 56, "BB3+", { size: 11, color: C.muted, weight: "bold" });
        svg.text(edge + 8, 56, withModule ? "the module" : "", { size: 11, color: C.muted, weight: "bold" });
        svg.line(edge, 46, edge, 226, { color: C.axis, dash: "5 4" });
        svg.text(edge, 240, "slot connector", { anchor: "middle", size: 10, color: C.muted });
        // the pull-up
        svg.line(node.x - 20, 66, node.x + 20, 66, { color: C.text, width: 1.5 });
        svg.text(node.x + 26, 70, "3.3 V", { size: 11 });
        svg.line(node.x, 66, node.x, 80, { color: C.text });
        svg.rect(node.x - 6, 80, 12, 40, { stroke: C.text, fill: "#ffffff" });
        svg.text(node.x - 12, 104, "pull-up", { anchor: "end", size: 11 });
        svg.line(node.x, 120, node.x, node.y, { color: C.text });
        svg.circle(node.x, node.y, 3, { fill: C.text });
        // BOOT0
        const wireEnd = withModule ? edge + 70 : edge;
        svg.line(node.x, node.y, wireEnd, node.y, { color: C.text });
        svg.text((node.x + edge) / 2 + 6, node.y - 6, "BOOT0", { anchor: "middle", size: 11, mono: true });
        if (withModule) {
            svg.line(wireEnd, node.y, wireEnd, 152, { color: C.text });
            svg.rect(wireEnd - 6, 152, 12, 40, { stroke: C.text, fill: "#ffffff" });
            svg.text(wireEnd + 12, 176, "10 kΩ", { size: 11 });
            svg.line(wireEnd, 192, wireEnd, 204, { color: C.text });
            svg.line(wireEnd - 12, 204, wireEnd + 12, 204, { color: C.text, width: 1.5 });
            svg.line(wireEnd - 7, 209, wireEnd + 7, 209, { color: C.text, width: 1.5 });
            svg.line(wireEnd - 3, 214, wireEnd + 3, 214, { color: C.text, width: 1.5 });
        } else {
            svg.circle(edge, node.y, 3, { stroke: C.text, fill: "#ffffff" });
        }
        // what BB3+ reads
        svg.arrow(node.x, node.y, node.x, 182, { color: withModule ? C.green : C.red });
        svg.text(node.x, 200, withModule ? "reads low:\na module" : "reads high:\nthe slot is empty", { anchor: "middle", size: 12, weight: "bold", color: withModule ? C.green : C.red });
    };
    side(24, true);
    side(410, false);
    svg.text(24, 260, "Then BB3+ removes the pull-up from the occupied slots: with it, BOOT0 would sit at about 0.7 V.", { size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// module_protocol.md: Frames

function frameLayout() {
    const svg = new Svg(760, 330);

    // a record
    title(svg, 24, 28, "A record", { size: 13 });
    const by = 40;
    svg.box(24, by, 80, 30, "tag: u16", { fill: C.blueFill, stroke: STROKE.blue, size: 12, rx: 0 });
    svg.box(104, by, 160, 30, "length: u32", { fill: C.blueFill, stroke: STROKE.blue, size: 12, rx: 0 });
    svg.box(264, by, 280, 30, "value: length bytes", { fill: "#ffffff", stroke: STROKE.blue, size: 12, rx: 0 });
    svg.text(554, by + 20, "then the next record", { size: 11, color: C.muted });

    // the example frame
    title(svg, 24, 108, "The example frame, byte by byte", { size: 13 });
    const ey = 120;
    const cw = 29;
    const groups = [
        { bytes: ["03", "00"], label: "tag 3:\nSYNC_ACK", fill: C.greenFill },
        { bytes: ["04", "00", "00", "00"], label: "length 4", fill: C.greenFill },
        { bytes: ["07", "00", "00", "00"], label: "sequence\nnumber 7", fill: "#ffffff" },
        { bytes: ["51", "C3"], label: "tag 50001:\nfield 1", fill: C.blueFill },
        { bytes: ["04", "00", "00", "00"], label: "length 4", fill: C.blueFill },
        { bytes: ["00", "00", "20", "40"], label: "2.5,\na float", fill: "#ffffff" },
        { bytes: ["00", "00", "…"], label: "tag 0:\nthe end", fill: C.grayFill },
    ];
    let x = 24;
    for (const group of groups) {
        const gx = x;
        for (const byte of group.bytes) {
            svg.box(x, ey, cw, 28, byte, { fill: group.fill, stroke: C.axis, size: 12, mono: true, rx: 0 });
            x += cw;
        }
        svg.line(gx + 2, ey + 36, x - 2, ey + 36, { color: C.muted });
        svg.text((gx + x) / 2, ey + 52, group.label, { anchor: "middle", size: 11, color: C.muted });
        x += 6;
    }

    // a frame of a module
    title(svg, 24, 236, "A frame from a module: the records in their order", { size: 13 });
    const fy = 248;
    const parts = [
        ["SYNC_ACK", 74, C.greenFill],
        ["SCPI_RESPONSE", 112, C.orangeFill],
        ["module fields", 110, C.blueFill],
        ["TRACE_DATA", 98, C.tealFill],
        ["FIELD_SYNC", 86, C.purpleFill],
        ["FIELD_SAMPLES: the rest", 232, C.yellowFill],
    ];
    x = 24;
    for (const [label, w, fill] of parts) {
        svg.box(x, fy, w, 32, label, { fill, stroke: "#ffffff", width: 2, size: 11, rx: 0 });
        x += w;
    }
    svg.rect(24, fy, x - 24, 32, { stroke: C.axis });
    svg.text(24, fy + 52, "1024 bytes over SPI. Not to scale, and a record is there only when the module has something to send.", { size: 12, color: C.muted });
    return svg;
}

function assetsChunks() {
    const svg = new Svg(760, 262);
    const fw = 92;
    const X = i => 30 + i * (fw + 9);

    svg.text(30, 34, "BB3+ to the module", { size: 12, weight: "bold" });
    svg.text(152, 34, "the request: an ASSETS record with no value", { size: 11, color: C.muted });
    svg.text(30, 100, "The module to BB3+", { size: 12, weight: "bold" });
    for (let i = 0; i < 7; i++) {
        svg.box(X(i), 42, fw, 26, i == 0 ? "ASSETS" : "", { fill: i == 0 ? C.orangeFill : "#ffffff", stroke: i == 0 ? C.orange : C.border, size: 11, mono: true });
        svg.text(X(i) + fw / 2, 206, `frame ${i + 1}`, { anchor: "middle", size: 11, color: C.muted });
    }

    const y = 108;
    const h = 78;
    // built before the request
    svg.box(X(0), y, fw, h, "other\nrecords", { fill: "#f6f8fa", stroke: C.border, size: 11, color: C.muted, dash: "3 2" });
    svg.text(X(0) + fw / 2, 224, "skipped", { anchor: "middle", size: 11, color: C.muted });
    // the assets
    svg.box(X(1), y, fw, 22, "FIRMWARE_INFO", { fill: C.purpleFill, stroke: STROKE.purple, size: 10, rx: 3 });
    svg.box(X(1), y + 24, fw, h - 24, "ASSETS\noffset 0", { fill: C.greenFill, stroke: STROKE.green, size: 11, rx: 3 });
    svg.box(X(2), y, fw, h, "ASSETS\nchunk 2", { fill: C.greenFill, stroke: STROKE.green, size: 11, rx: 3 });
    svg.box(X(3), y, fw, h, "ASSETS\nchunk 3", { fill: C.greenFill, stroke: STROKE.green, size: 11, rx: 3 });
    svg.box(X(4), y, fw, h, "…", { fill: C.greenFill, stroke: STROKE.green, size: 13, rx: 3 });
    svg.box(X(5), y, fw, 46, "ASSETS\nthe last chunk", { fill: C.greenFill, stroke: STROKE.green, size: 11, rx: 3 });
    svg.box(X(6), y, fw, h, "all the\nmodule fields", { fill: C.blueFill, stroke: STROKE.blue, size: 11, rx: 3 });
    svg.dim(X(1), X(5) + fw, 196, "", { color: C.muted, ticks: false });
    svg.text((X(1) + X(5) + fw) / 2, 226, "the assets, a chunk in each frame and nothing else", { anchor: "middle", size: 11, color: C.muted });
    svg.text(30, 252, "BB3+ waits 1 s for the first chunk and skips the records before it. A chunk with the offset 0 starts the assets again.", { size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// module_protocol.md: Field sample streams

function fieldSync() {
    const svg = new Svg(760, 262);
    const pulse = 420;
    const lanes = [
        { name: "module A", y: 64, start: 110, period: 40, first: 1200 },
        { name: "module B", y: 150, start: 130, period: 52, first: 950 },
    ];
    svg.line(pulse, 36, pulse, 214, { color: C.orange, width: 2 });
    svg.text(pulse, 28, "sync pulse", { anchor: "middle", size: 12, weight: "bold", color: C.orange });

    for (const lane of lanes) {
        svg.text(24, lane.y + 18, lane.name, { size: 12, weight: "bold" });
        const current = Math.floor((pulse - lane.start) / lane.period);
        const fraction = (pulse - lane.start - current * lane.period) / lane.period;
        for (let k = 0; lane.start + k * lane.period < 740; k++) {
            const x = lane.start + k * lane.period;
            const w = Math.min(lane.period, 740 - x);
            const isCurrent = k == current;
            svg.rect(x, lane.y, w - 2, 28, { fill: isCurrent ? C.orangeFill : C.blueFill, stroke: isCurrent ? C.orange : STROKE.blue, rx: 2 });
            if (w > 30) {
                svg.text(x + (w - 2) / 2, lane.y + 14, `${lane.first + k}`, { anchor: "middle", baseline: "middle", size: 10, color: C.muted });
            }
        }
        const x = lane.start + current * lane.period;
        svg.rect(x, lane.y + 24, pulse - x, 4, { fill: C.orange });
        svg.text(pulse + 8, lane.y + 46, `sample ${lane.first + current}, fraction ${fraction.toFixed(2)}`, { size: 12, mono: true });
    }
    svg.text(24, 234, "Each box is a reading. Each module has its own clock, so the readings of two modules slowly drift apart. FIELD_SYNC", { size: 12, color: C.muted });
    svg.text(24, 252, "says which sample was in progress at the pulse and how much of it was over (the orange line), so BB3+ can align them.", { size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// module_protocol.md: Traces

function traceRecords() {
    const svg = new Svg(760, 378);
    const x0 = 120;
    const scale = 600 / 1024;
    const header = 22;
    const record = count => header + 4 * count;
    const frames = [
        [["other", 1024 - record(180)], [50, 0, 180]],
        [["other", 1024 - record(245)], [50, 180, 245]],
        [["other", 1024 - record(176) - record(63)], [50, 425, 176], [51, 0, 63]],
        [["other", 1024 - record(245)], [51, 63, 245]],
        [["other", 1024 - record(245)], [51, 308, 245]],
        [["other", 22], [51, 553, 48, true]],
    ];
    const fill = field => (field == 50 ? [C.blueFill, STROKE.blue] : [C.tealFill, STROKE.teal]);

    title(svg, 24, 28, "The frames, 1024 bytes each over SPI", { size: 13 });
    frames.forEach((parts, i) => {
        const y = 40 + i * 30;
        svg.text(24, y + 16, `frame ${i + 1}`, { size: 12 });
        let x = x0;
        for (const part of parts) {
            if (part[0] == "other") {
                const w = part[1] * scale;
                svg.box(x, y, w, 22, w > 100 ? "other records" : "", { fill: C.grayFill, stroke: "#ffffff", rx: 0, size: 11, color: C.muted });
                x += w;
            } else {
                const [field, first, count, last] = part;
                const w = record(count) * scale;
                const [f, s] = fill(field);
                svg.box(x, y, w, 22, `field ${field}: ${first}–${first + count - 1}${last ? ", LAST" : ""}`, { fill: f, stroke: s, rx: 0, size: 11 });
                x += w;
            }
        }
        if (x < x0 + 590) {
            svg.text(x + 10, y + 15, "the rest: other records, e.g. FIELD_SAMPLES", { size: 11, color: C.muted });
        }
        svg.rect(x0, y, 600, 22, { stroke: C.axis });
    });

    title(svg, 24, 246, "The points of the two traces, 601 each", { size: 13 });
    const traces = [
        { field: 50, y: 258, parts: [[0, 180, 1], [180, 425, 2], [425, 601, 3]] },
        { field: 51, y: 312, parts: [[0, 63, 3], [63, 308, 4], [308, 553, 5], [553, 601, 6]] },
    ];
    const px = p => x0 + p * (600 / 601);
    for (const trace of traces) {
        svg.text(24, trace.y + 16, `field ${trace.field}`, { size: 12 });
        const [f, s] = fill(trace.field);
        for (const [first, end, frame] of trace.parts) {
            svg.box(px(first), trace.y, px(end) - px(first), 22, `frame ${frame}`, { fill: f, stroke: s, rx: 0, size: 11 });
            svg.text(px(first), trace.y + 36, `${first}`, { anchor: first == 0 ? "start" : "middle", size: 10, color: C.muted });
        }
        svg.text(px(601), trace.y + 36, "600", { anchor: "end", size: 10, color: C.muted });
    }
    svg.text(24, 370, "A record takes the points that fit in the room the frame has left. The capture is 17 in all the records.", { size: 12, color: C.muted });
    return svg;
}

const IMAGES = {
    "module-overview.svg": moduleOverview,
    "data-exchange.svg": dataExchange,
    "slot-views.svg": slotViews,
    "status-registers.svg": statusRegisters,
    "streams.svg": streams,
    "trace-points.svg": tracePoints,
    "trace-double-buffer.svg": traceDoubleBuffer,
    "firmware-layers.svg": firmwareLayers,
    "channel-numbers.svg": channelNumbers,
    "trigger-ramp.svg": triggerRamp,
    "list-steps.svg": listSteps,
    "waveform-shapes.svg": waveformShapes,
    "spi-exchange.svg": spiExchange,
    "slot-detection.svg": slotDetection,
    "frame-layout.svg": frameLayout,
    "assets-chunks.svg": assetsChunks,
    "field-sync.svg": fieldSync,
    "trace-records.svg": traceRecords,
};

for (const [name, make] of Object.entries(IMAGES)) {
    write(DIR, name, make());
}
console.log(`${Object.keys(IMAGES).length} pictures in ${DIR}`);
