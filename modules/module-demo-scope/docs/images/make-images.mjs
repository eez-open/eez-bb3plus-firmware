/*
 * EEZ BB3+ Demo Scope module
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

// Makes the SVG pictures of how-a-scope-works.md in this folder:
//
//   node make-images.mjs

import path from "node:path";
import { fileURLToPath } from "node:url";
import { Svg, C, area, curve, grid, marker, write } from "../../../interface/docs/images/svg-lib.mjs";

const DIR = path.dirname(fileURLToPath(import.meta.url));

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

function title(svg, x, y, text, o = {}) {
    svg.text(x, y, text, { size: 14, weight: "bold", ...o });
}

function dot(svg, x, y, color, r = 3) {
    svg.circle(x, y, r, { fill: color });
}

////////////////////////////////////////////////////////////////////////////////
// 1. What a scope shows

function scopeScreen() {
    const svg = new Svg(760, 480);
    const sx = 150;
    const sy = 60;
    const div = 46;
    grid(svg, sx, sy, 10 * div, 8 * div, 10, 8, { dark: true });
    const a = area(sx, sy, 10 * div, 8 * div, 0, 10, -4, 4);

    // CH1: a sine of 3 Vpp and 1 kHz at 1 V/div and 500 us/div, its 0 V
    // 1.5 divisions up, the trigger at 0 V rising in the middle
    svg.polyline(curve(a, x => 1.5 + 1.5 * Math.sin(Math.PI * (x - 5)), 0, 10, 500), { color: C.ch1, width: 2 });
    // CH2: a square from 0 to 2 V, its 0 V 3 divisions down
    const square = [];
    for (let k = -3; k <= 3; k++) {
        const x0 = 5 + 2 * k;
        square.push([x0, -3], [x0 + 0.02, -1], [x0 + 1, -1], [x0 + 1.02, -3]);
    }
    svg.polyline(square.filter(([x]) => x >= 0 && x <= 10).map(([x, y]) => [a.X(x), a.Y(y)]), { color: C.ch2, width: 2 });

    svg.text(sx + 8, sy + 18, "CH1  1 V/div", { size: 12, color: C.ch1, weight: "bold" });
    svg.text(sx + 8, sy + 34, "CH2  1 V/div", { size: 12, color: C.ch2, weight: "bold" });
    svg.text(sx + 10 * div - 8, sy + 18, "500 µs/div", { size: 12, color: "#d0d7de", anchor: "end", weight: "bold" });

    marker(svg, "left", sx, a.Y(1.5), C.ch1, "1");
    marker(svg, "left", sx, a.Y(-3), C.ch2, "2");
    marker(svg, "right", sx + 10 * div, a.Y(1.5), C.trigger, "T");
    marker(svg, "top", a.X(5), sy, C.trigger, "T");

    // one division
    svg.rect(a.X(9), a.Y(-3), div, div, { stroke: "#ffffff", width: 2 });

    // the labels around the screen
    svg.text(122, a.Y(1.5), "0 V of\nchannel 1", { anchor: "end", baseline: "middle" });
    svg.text(122, a.Y(-3), "0 V of\nchannel 2", { anchor: "end", baseline: "middle" });
    svg.dimV(124, a.Y(3.5), a.Y(2.5), "", { color: C.muted });
    svg.text(116, a.Y(3), "1 division:\n1 V of CH1", { anchor: "end", baseline: "middle", color: C.muted, size: 12 });
    svg.text(640, a.Y(1.5), "trigger level", { baseline: "middle" });
    svg.text(640, a.Y(-3.5), "one division", { baseline: "middle" });
    svg.line(sx + 10 * div + 2, a.Y(-3.5), 634, a.Y(-3.5), { color: C.muted });
    svg.text(a.X(5) + 16, 30, "trigger point: the middle of the screen", { baseline: "middle" });
    svg.dim(sx, sx + 10 * div, sy + 8 * div + 18, "10 divisions × 500 µs/div = 5 ms of time across the screen", { below: true, size: 13, labelColor: C.text });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// 2. The way of a signal

function signalPath() {
    const svg = new Svg(760, 312);
    const w = 118;
    const h = 56;
    const gap = 28;
    const x0 = 22;
    const y1 = 70;
    const y2 = 200;

    // the parts, their color and what they set
    const row1 = [
        ["Probe", "1x, 10x, 100x", C.grayFill],
        ["Coupling", "DC, AC, GND", C.blueFill],
        ["Attenuator,\namplifier", "V/div, offset", C.blueFill],
        ["Filter", "bandwidth", C.blueFill],
        ["ADC", "50 MSa/s, 12 bits", C.greenFill],
    ];
    const row2 = [
        ["FPGA", "decimation, trigger", C.greenFill],
        ["Sample\nmemory", "16 MB", C.greenFill],
        ["MCU", "traces, measurements", C.purpleFill],
        ["Screen", "the BB3+ display", C.grayFill],
    ];

    // the groups
    svg.rect(x0 + w + gap - 10, y1 - 30, 3 * w + 2 * gap + 20, h + 64, { fill: "#f4f8fe", stroke: "#b9cff2", rx: 10, dash: "4 3" });
    svg.text(x0 + w + gap, y1 - 12, "The front end: analog (sections 3 and 4)", { size: 12, color: C.blue, weight: "bold" });

    const boxAt = (x, y, [label, sub, fill]) => {
        svg.box(x, y, w, h, label, { fill, weight: "bold" });
        svg.text(x + w / 2, y + h + 15, sub, { anchor: "middle", size: 12, color: C.muted });
    };
    row1.forEach((part, i) => boxAt(x0 + i * (w + gap), y1, part));
    // the second row from right to left, below the end of the first one
    const right = x0 + 4 * (w + gap);
    row2.forEach((part, i) => boxAt(right - i * (w + gap), y2, part));

    for (let i = 0; i < 4; i++) {
        svg.arrow(x0 + i * (w + gap) + w + 2, y1 + h / 2, x0 + (i + 1) * (w + gap) - 2, y1 + h / 2, { color: C.muted });
        if (i < 3) {
            svg.arrow(right - i * (w + gap) - 2, y2 + h / 2, right - (i + 1) * (w + gap) + w + 2, y2 + h / 2, { color: C.muted });
        }
    }
    svg.arrow(right + w / 2, y1 + h + 22, right + w / 2, y2 - 4, { color: C.muted });

    svg.text(right - 3 * (w + gap) - 6, y2 + h + 42,"Digital: the FPGA keeps up with the ADC, the MCU works at its own speed (section 15)", { size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// 4. The front end

function lightPanel(svg, x, y, w, h) {
    grid(svg, x, y, w, h, 10, 8, { ticks: false });
    return area(x, y, w, h, 0, 10, -4, 4);
}

function coupling() {
    const svg = new Svg(760, 270);
    const ripple = x => 0.5 * Math.sin((2 * Math.PI * x) / 5);
    const panels = [
        ["DC", "everything: the 3 V and the ripple", x => 3 + ripple(x)],
        ["AC", "the ripple alone, without the average", ripple],
        ["GND", "0 V: it shows where 0 V is", () => 0],
    ];
    panels.forEach(([name, caption, fn], i) => {
        const x = 50 + i * 240;
        title(svg, x, 34, name);
        const a = lightPanel(svg, x, 50, 200, 160);
        svg.polyline(curve(a, fn, 0, 10), { color: C.blue, width: 2 });
        // the 0 V mark
        svg.polygon([[x - 12, a.Y(0) - 6], [x - 2, a.Y(0)], [x - 12, a.Y(0) + 6]], { fill: C.blue });
        svg.text(x + 100, 232, caption, { anchor: "middle", size: 12, color: C.muted });
    });
    svg.text(380, 256, "A ripple of 1 Vpp on 3 V DC, at 1 V/div. The arrow on the left is 0 V.", { anchor: "middle", size: 12, color: C.muted });
    return svg;
}

function clipping() {
    const svg = new Svg(760, 320);
    const a = area(130, 44, 500, 252, 0, 10, -6.3, 6.3);
    // the range of the ADC
    svg.rect(a.X(0), a.Y(5), 500, a.Y(-5) - a.Y(5), { fill: C.orangeFill });
    grid(svg, a.X(0), a.Y(4), 500, a.Y(-4) - a.Y(4), 10, 8, { ticks: false });
    svg.rect(a.X(0), a.Y(5), 500, a.Y(-5) - a.Y(5), { stroke: C.orange, dash: "5 3" });

    const signal = x => 5.9 * Math.sin((2 * Math.PI * x) / 4);
    svg.polyline(curve(a, signal, 0, 10), { color: C.gray, width: 1.5, dash: "4 3" });
    svg.polyline(curve(a, x => Math.max(-5, Math.min(5, signal(x))), 0, 10), { color: C.blue, width: 2.5 });

    svg.dimV(a.X(0) - 14, a.Y(4), a.Y(-4), "the screen:\n8 divisions", { left: true, labelColor: C.text, size: 13 });
    svg.dimV(a.X(10) + 16, a.Y(5), a.Y(-5), "the ADC range:\n10 divisions", { labelColor: C.orange, color: C.orange, size: 13 });
    // the signal is above the range from 0.64 to 1.36 divisions: the label
    // goes above it, with an arrow to the flat top
    svg.text(a.X(1.75), 27, "clipped: the ADC gives its largest number", { size: 12, color: C.text });
    svg.arrow(a.X(1.7), 26, a.X(1.15), a.Y(5) - 2, { color: C.text, width: 1 });
    svg.text(a.X(3.6), a.Y(-5.9) + 18, "the signal beyond the range (dashed) is lost", { size: 12, color: C.muted });
    return svg;
}

function bandwidth() {
    const svg = new Svg(760, 310);

    // the size of a sine against its frequency
    title(svg, 30, 30, "How large a sine shows");
    const left = { x: 74, y: 50, w: 286, h: 200 };
    const decade = left.w / 3;
    const fx = f => left.x + Math.log10(f / 1e5) * decade;
    const fy = v => left.y + left.h - (v / 110) * left.h;
    svg.rect(left.x, left.y, left.w, left.h, { stroke: C.border });
    for (const [f, label] of [[1e5, "100 kHz"], [1e6, "1 MHz"], [1e7, "10 MHz"], [1e8, "100 MHz"]]) {
        svg.line(fx(f), left.y, fx(f), left.y + left.h, { color: C.grid });
        svg.text(fx(f), left.y + left.h + 16, label, { anchor: "middle", size: 11, color: C.muted });
    }
    for (const v of [0, 50, 100]) {
        svg.line(left.x, fy(v), left.x + left.w, fy(v), { color: C.grid });
        svg.text(left.x - 6, fy(v), `${v} %`, { anchor: "end", baseline: "middle", size: 11, color: C.muted });
    }
    const response = fc => f => 100 / Math.sqrt(1 + (f / fc) ** 4);
    const points = fc => {
        const list = [];
        for (let i = 0; i <= 300; i++) {
            const f = 1e5 * 10 ** (i / 100);
            list.push([fx(f), fy(response(fc)(f))]);
        }
        return list;
    };
    svg.polyline(points(2e6), { color: C.purple, width: 2, dash: "6 4" });
    svg.polyline(points(1e7), { color: C.blue, width: 2.5 });
    svg.line(left.x, fy(70.7), fx(1e7), fy(70.7), { color: C.orange, dash: "4 3" });
    svg.line(fx(1e7), fy(70.7), fx(1e7), left.y + left.h, { color: C.orange, dash: "4 3" });
    dot(svg, fx(1e7), fy(70.7), C.orange, 4);
    svg.text(left.x - 6, fy(70.7), "70.7 %", { anchor: "end", baseline: "middle", size: 11, color: C.orange, weight: "bold" });
    svg.text(fx(1e7) + 8, fy(70.7) - 10, "the bandwidth:\n10 MHz", { size: 12, color: C.blue });
    svg.text(fx(2.2e5), fy(36), "bandwidth limit on:\n2 MHz", { size: 12, color: C.purple });
    svg.text(left.x + left.w / 2, left.y + left.h + 36, "frequency of the sine", { anchor: "middle", size: 12, color: C.muted });

    // an edge
    title(svg, 430, 30, "How fast an edge looks");
    const right = area(446, 50, 286, 200, 0, 140, -0.1, 1.15);
    svg.rect(right.x, right.y, right.w, right.h, { stroke: C.border });
    for (const t of [0, 20, 40, 60, 80, 100, 120, 140]) {
        svg.text(right.X(t), right.y + right.h + 16, `${t}`, { anchor: "middle", size: 11, color: C.muted });
    }
    svg.text(right.x + right.w / 2, right.y + right.h + 36, "time in ns", { anchor: "middle", size: 12, color: C.muted });
    const start = 20;
    const tau = 35 / 2.197;
    svg.polyline([[right.X(0), right.Y(0)], [right.X(start), right.Y(0)], [right.X(start), right.Y(1)], [right.X(140), right.Y(1)]], { color: C.gray, width: 1.5, dash: "4 3" });
    svg.polyline(curve(right, t => (t < start ? 0 : 1 - Math.exp(-(t - start) / tau)), 0, 140), { color: C.blue, width: 2.5 });
    const t10 = start + tau * Math.log(1 / 0.9);
    const t90 = start + tau * Math.log(10);
    for (const [level, label] of [[0.1, "10 %"], [0.9, "90 %"]]) {
        svg.line(right.X(0), right.Y(level), right.X(140), right.Y(level), { color: C.orange, dash: "4 3" });
        svg.text(right.X(140) - 4, right.Y(level) + (level < 0.5 ? -6 : 14), label, { anchor: "end", size: 11, color: C.orange });
    }
    svg.line(right.X(t10), right.Y(0.1), right.X(t10), right.Y(-0.02), { color: C.orange });
    svg.line(right.X(t90), right.Y(0.9), right.X(t90), right.Y(-0.02), { color: C.orange });
    svg.dim(right.X(t10), right.X(t90), right.Y(0.03), "", { color: C.orange, ticks: false });
    svg.text(right.X(t90) + 6, right.Y(0.3), "rise time:\n0.35 / 10 MHz\n= 35 ns", { size: 12, color: C.text });
    svg.text(right.X(start) + 4, right.Y(1) - 8, "the signal (dashed)", { size: 11, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// 5. The ADC

function resolution() {
    const svg = new Svg(760, 270);
    const panels = [
        ["8 bits: 25.6 codes in a division", 25.6, "one code is 39 mV at 1 V/div"],
        ["12 bits: 410 codes in a division", 409.6, "one code is 2.4 mV at 1 V/div"],
    ];
    const signal = t => 0.5 + 0.42 * Math.sin(2 * Math.PI * t);
    panels.forEach(([name, codes, caption], i) => {
        const x = 40 + i * 370;
        title(svg, x, 32, name);
        const a = area(x, 46, 320, 180, 0, 1, 0, 1);
        svg.rect(a.x, a.y, a.w, a.h, { stroke: C.border });
        if (codes < 100) {
            for (let k = 0; k <= codes; k++) {
                svg.line(a.x, a.Y(k / codes), a.x + a.w, a.Y(k / codes), { color: C.grid });
            }
        }
        svg.polyline(curve(a, signal, 0, 1), { color: C.gray, width: 1, dash: "3 3" });
        svg.polyline(curve(a, t => Math.round(signal(t) * codes) / codes, 0, 1, 2000), { color: C.blue, width: 2 });
        svg.text(x + 160, 246, caption, { anchor: "middle", size: 12, color: C.muted });
    });
    svg.text(380, 264, "The same signal, one division high. The gray lines are the codes of 8 bits.", { anchor: "middle", size: 11, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// 6. The sample memory and the sample rate

function decimation() {
    const svg = new Svg(760, 286);
    const count = 46;
    const x0 = 40;
    const step = 680 / (count - 1);
    const value = i => Math.sin((2 * Math.PI * i) / 30);
    const row = (y, keep, label) => {
        title(svg, x0, y - 50, label);
        const points = [];
        for (let i = 0; i < count; i++) {
            points.push([x0 + i * step, y - 30 * value(i)]);
        }
        svg.polyline(points, { color: C.grid, width: 1.5 });
        points.forEach(([x, py], i) => {
            if (keep(i)) {
                dot(svg, x, py, C.blue, 3.5);
            } else {
                svg.circle(x, py, 3, { stroke: C.gray, fill: "#ffffff" });
            }
        });
    };
    row(90, () => true, "The ADC: a sample every 20 ns (50 MSa/s)");
    svg.dim(x0 + 3 * step, x0 + 4 * step, 136, "", {});
    svg.text(x0 + 4 * step + 8, 140, "20 ns", { size: 12, color: C.muted });
    row(220, i => i % 3 == 0, "Decimation by 3: one sample of every 3 is kept, every 60 ns (16.7 MSa/s)");
    svg.dim(x0 + 6 * step, x0 + 9 * step, 266, "", {});
    svg.text(x0 + 9 * step + 8, 270, "60 ns", { size: 12, color: C.muted });
    return svg;
}

function sampleRate() {
    const svg = new Svg(760, 340);
    const p = { x: 96, y: 40, w: 600, h: 230 };
    const xDecades = 5; // 1 us .. 100 ms
    const yDecades = 4; // 10 kSa/s .. 100 MSa/s
    const X = t => p.x + (Math.log10(t / 1e-6) / xDecades) * p.w;
    const Y = r => p.y + p.h - (Math.log10(r / 1e4) / yDecades) * p.h;
    svg.rect(p.x, p.y, p.w, p.h, { stroke: C.border });
    ["1 µs", "10 µs", "100 µs", "1 ms", "10 ms", "100 ms"].forEach((label, i) => {
        const t = 1e-6 * 10 ** i;
        svg.line(X(t), p.y, X(t), p.y + p.h, { color: C.grid });
        svg.text(X(t), p.y + p.h + 16, label, { anchor: "middle", size: 11, color: C.muted });
    });
    ["10 kSa/s", "100 kSa/s", "1 MSa/s", "10 MSa/s", "100 MSa/s"].forEach((label, i) => {
        const r = 1e4 * 10 ** i;
        svg.line(p.x, Y(r), p.x + p.w, Y(r), { color: C.grid });
        svg.text(p.x - 6, Y(r), label, { anchor: "end", baseline: "middle", size: 11, color: C.muted });
    });
    svg.text(p.x + p.w / 2, p.y + p.h + 36, "time per division", { anchor: "middle", size: 12, color: C.muted });
    svg.text(p.x, p.y - 12, "sample rate", { size: 12, color: C.muted });

    // the rate of a record that holds the screen: the ADC rate divided by the
    // smallest whole number that makes the record fit
    const rate = (t, depth) => 50e6 / Math.max(1, Math.ceil((50e6 * 10 * t) / depth));
    const line = depth => {
        const list = [];
        for (let i = 0; i <= 2000; i++) {
            const t = 1e-6 * 10 ** ((i / 2000) * xDecades);
            list.push([X(t), Y(rate(t, depth))]);
        }
        return list;
    };
    svg.polyline(line(8 * 1024 * 1024), { color: C.orange, width: 2, dash: "6 4" });
    svg.polyline(line(4 * 1024 * 1024), { color: C.blue, width: 2.5 });
    // the labels of the falling part go below and left of their point, where
    // the lines are above
    for (const [t, label, dx, dy] of [[500e-6, "500 µs/div: 50 MSa/s", -10, -12], [5e-3, "5 ms: 50 MSa/s", -8, -12], [10e-3, "10 ms: 25 MSa/s", -10, 18], [50e-3, "50 ms: 8.33 MSa/s", -8, 18]]) {
        const r = rate(t, 4 * 1024 * 1024);
        dot(svg, X(t), Y(r), C.blue, 4);
        svg.text(X(t) + dx, Y(r) + dy, label, { anchor: dx < 0 ? "end" : "start", size: 11, color: C.text });
    }
    svg.text(X(2e-6), Y(5e7) + 22, "the record fits: the full rate of the ADC", { size: 12, color: C.text });
    svg.text(X(1.2e-3), Y(3e5), "the memory is full:\nthe rate drops", { size: 12, color: C.text });
    svg.line(p.x + 12, p.y + p.h + 52, p.x + 40, p.y + p.h + 52, { color: C.blue, width: 2.5 });
    svg.text(p.x + 46, p.y + p.h + 56, "two channels on: 4 M samples each", { size: 12 });
    svg.line(p.x + 300, p.y + p.h + 52, p.x + 328, p.y + p.h + 52, { color: C.orange, width: 2, dash: "6 4" });
    svg.text(p.x + 334, p.y + p.h + 56, "one channel on: 8 M samples", { size: 12 });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// 7. Aliasing

function aliasing() {
    const svg = new Svg(760, 260);
    const a = area(40, 50, 680, 150, 0, 16, -1.25, 1.25);
    svg.line(a.X(0), a.Y(0), a.X(16), a.Y(0), { color: C.grid });
    // 15 periods in 16 samples: the samples trace one period backwards
    const f = 15 / 16;
    svg.polyline(curve(a, t => Math.sin(2 * Math.PI * f * t), 0, 16, 1600), { color: "#9fbbe8", width: 1.3 });
    svg.polyline(curve(a, t => Math.sin(2 * Math.PI * (f - 1) * t), 0, 16, 400), { color: C.orange, width: 2.5, dash: "7 4" });
    for (let i = 0; i <= 16; i++) {
        svg.line(a.X(i), a.Y(-1.25), a.X(i), a.Y(-1.12), { color: C.muted });
        svg.circle(a.X(i), a.Y(Math.sin(2 * Math.PI * f * i)), 4.5, { fill: C.orange, stroke: "#ffffff", width: 1.5 });
    }
    svg.line(56, 30, 84, 30, { color: "#9fbbe8", width: 2 });
    svg.text(90, 34, "the signal", { size: 12 });
    svg.line(190, 30, 218, 30, { color: C.orange, width: 2.5, dash: "7 4" });
    svg.text(224, 34, "what the samples show", { size: 12 });
    svg.circle(392, 30, 4.5, { fill: C.orange });
    svg.text(402, 34, "a sample", { size: 12 });
    svg.text(380, 228, "Each sample comes a little later in its period than the one before: 199 kHz at 200 kSa/s shows as 1 kHz.", { anchor: "middle", size: 12, color: C.muted });
    svg.text(380, 246, "Drawn with 15 periods in 16 samples, so that the periods can be seen.", { anchor: "middle", size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// 8. The acquisition modes

function acquisitionModes() {
    const svg = new Svg(760, 450);
    const count = 64;
    const per = 8;
    const x0 = 196;
    const x1 = 736;
    const step = (x1 - x0) / (count - 1);
    const noise = noiseSequence(count, 7);
    const glitch = 37;
    const value = i => 0.55 * Math.sin((2 * Math.PI * i) / 64) + 0.08 * noise[i] + (i == glitch ? 1.3 : 0);
    const values = Array.from({ length: count }, (_, i) => value(i));
    const sx = i => x0 + i * step;
    const rowY = [92, 196, 294, 392];
    const scale = 34;

    const separators = y => {
        for (let k = 0; k <= count / per; k++) {
            const x = sx(k * per) - step / 2;
            svg.line(x, y - 58, x, y + 40, { color: C.grid });
        }
    };
    const label = (y, name, text) => {
        svg.text(24, y - 8, name, { weight: "bold", size: 14 });
        svg.text(24, y + 10, text, { size: 12, color: C.muted });
    };

    // the ADC samples
    separators(rowY[0]);
    label(rowY[0], "ADC samples", "64 of them, in 8 intervals");
    svg.polyline(values.map((v, i) => [sx(i), rowY[0] - scale * v]), { color: C.grid, width: 1.2 });
    values.forEach((v, i) => dot(svg, sx(i), rowY[0] - scale * v, i == glitch ? C.red : C.blue, 2.6));
    svg.text(sx(glitch) + 8, rowY[0] - scale * values[glitch] + 4, "a glitch", { size: 12, color: C.red });
    svg.dim(sx(0) - step / 2, sx(per) - step / 2, rowY[0] + 52, "", {});
    svg.text(sx(per) - step / 2 + 8, rowY[0] + 52, "one interval:\none sample of the record", { baseline: "middle", size: 11, color: C.muted, halo: true });

    const intervals = [];
    for (let k = 0; k < count / per; k++) {
        const part = values.slice(k * per, (k + 1) * per);
        intervals.push({
            first: part[0],
            min: Math.min(...part),
            max: Math.max(...part),
            mean: part.reduce((s, v) => s + v, 0) / part.length,
            x: sx(k * per + (per - 1) / 2),
            x0: sx(k * per),
        });
    }
    const glitchInterval = Math.floor(glitch / per);

    // Normal
    separators(rowY[1]);
    label(rowY[1], "Normal", "the first sample");
    svg.polyline(intervals.map(s => [s.x0, rowY[1] - scale * s.first]), { color: C.blue, width: 1.5 });
    intervals.forEach(s => dot(svg, s.x0, rowY[1] - scale * s.first, C.blue, 3.5));
    svg.text(intervals[glitchInterval].x, rowY[1] - 50, "the glitch is lost", { anchor: "middle", size: 12, color: C.red });

    // Peak detect
    separators(rowY[2]);
    label(rowY[2], "Peak detect", "the min and the max");
    intervals.forEach(s => {
        svg.line(s.x, rowY[2] - scale * s.min, s.x, rowY[2] - scale * s.max, { color: C.blue, width: 5, cap: "round" });
    });
    svg.text(intervals[glitchInterval].x + 10, rowY[2] - scale * intervals[glitchInterval].max + 4, "the glitch shows", { size: 12, color: C.green });

    // High resolution
    separators(rowY[3]);
    label(rowY[3], "High resolution", "the average");
    svg.polyline(intervals.map(s => [s.x, rowY[3] - scale * s.mean]), { color: C.blue, width: 1.5 });
    intervals.forEach(s => dot(svg, s.x, rowY[3] - scale * s.mean, C.blue, 3.5));
    svg.text(intervals[glitchInterval].x + 10, rowY[3] - scale * intervals[glitchInterval].mean - 12, "less noise, the glitch is small", { size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// 9. The trigger

function trigger() {
    const svg = new Svg(760, 310);
    const a = area(30, 50, 700, 180, -7, 7, -1.3, 1.3);
    const period = 3;
    const level = 0.4;
    const t0 = (-period * Math.asin(level)) / (2 * Math.PI);
    const signal = t => Math.sin((2 * Math.PI * (t - t0)) / period);

    // the screen
    svg.rect(a.X(-5), a.y, a.X(5) - a.X(-5), a.h, { fill: "#f6f9fe", stroke: C.blue, width: 1.5, rx: 4 });
    svg.text(a.X(-5) + 8, a.y + 18, "the screen", { size: 12, color: C.blue, weight: "bold" });
    svg.polyline(curve(a, signal, -7, -5, 60), { color: C.blue, width: 2, opacity: 0.3 });
    svg.polyline(curve(a, signal, 5, 7, 60), { color: C.blue, width: 2, opacity: 0.3 });
    svg.polyline(curve(a, signal, -5, 5, 400), { color: C.blue, width: 2.5 });

    // the level and the trigger point
    svg.line(a.X(-7), a.Y(level), a.X(7), a.Y(level), { color: C.orange, dash: "6 4", width: 1.5 });
    svg.text(a.X(-7) + 2, a.Y(level) - 8, "level", { size: 12, color: C.orange, weight: "bold" });
    svg.line(a.X(0), a.y - 8, a.X(0), a.y + a.h, { color: C.orange, width: 1 });
    svg.circle(a.X(0), a.Y(level), 6, { stroke: C.orange, width: 2.5, fill: "#ffffff" });
    svg.text(a.X(0), a.y - 14, "the trigger point: the signal crosses the level, rising", { anchor: "middle", size: 12, color: C.text });
    svg.arrow(a.X(-0.45), a.Y(-0.25), a.X(0.35), a.Y(0.95), { color: C.green, width: 1.8 });
    // below the level right of the trigger point the signal is high: free room
    svg.text(a.X(0.2), a.Y(-0.45), "slope: rising", { size: 12, color: C.green });

    svg.dim(a.X(-5), a.X(0), a.y + a.h + 16, "pre-trigger: recorded before the trigger", { below: true, size: 12, labelColor: C.text });
    svg.dim(a.X(0), a.X(5), a.y + a.h + 16, "recorded after the trigger", { below: true, size: 12, labelColor: C.text });
    svg.text(380, 298,"At a horizontal position of 0 the trigger point is in the middle. The faded parts are not on the screen.", { anchor: "middle", size: 12, color: C.muted });
    return svg;
}

function hysteresis() {
    const svg = new Svg(760, 290);
    const a = area(40, 40, 680, 190, -5, 5, -1.25, 1.25);
    const level = 0;
    const band = 0.3;
    const signal = t =>
        Math.tanh(t / 1.6) * 1.0 +
        0.13 * Math.sin(37 * t + 0.3) +
        0.08 * Math.sin(61 * t + 1.1) +
        0.05 * Math.sin(97 * t + 2.0);

    svg.rect(a.X(-5), a.Y(level), a.w, a.Y(level - band) - a.Y(level), { fill: C.greenFill });
    svg.line(a.X(-5), a.Y(level), a.X(5), a.Y(level), { color: C.orange, dash: "6 4", width: 1.5 });
    svg.text(a.X(5) - 4, a.Y(level) - 8, "level", { anchor: "end", size: 12, color: C.orange, weight: "bold" });
    svg.text(a.X(5) - 4, a.Y(level - band) - 6, "hysteresis", { anchor: "end", size: 12, color: C.green, weight: "bold" });

    const points = curve(a, signal, -5, 5, 3000);
    svg.polyline(points, { color: C.blue, width: 1.8 });

    // the rising crossings of the level, with and without the hysteresis
    let armed = false;
    let first = null;
    const crossings = [];
    let previous = signal(-5);
    for (let i = 1; i <= 3000; i++) {
        const t = -5 + (10 * i) / 3000;
        const v = signal(t);
        if (v < level - band) {
            armed = true;
        }
        if (previous < level && v >= level) {
            crossings.push(t);
            if (armed && first === null) {
                first = t;
                armed = false;
            }
        }
        previous = v;
    }
    for (const t of crossings) {
        svg.line(a.X(t), a.Y(level) + 10, a.X(t), a.Y(level) + 22, { color: C.red, width: 2 });
    }
    svg.circle(a.X(first), a.Y(level), 7, { stroke: C.green, width: 3, fill: "none" });
    svg.text(a.X(-5) + 4, a.y + a.h + 26, `Without the hysteresis the trigger fires at each red mark: ${crossings.length} times on one edge.`, { size: 12, color: C.red });
    svg.text(a.X(-5) + 4, a.y + a.h + 44, "With it, it fires once (green), and again only after the signal went below the green band.", { size: 12, color: C.green });
    svg.text(a.X(-5) + 4, a.y - 14, "A noisy rising edge", { size: 14, weight: "bold" });
    return svg;
}

function holdoff() {
    const svg = new Svg(760, 300);
    // three whole bursts, from just before the first one
    const t0 = -0.5;
    const t1 = 18.5;
    const a = area(170, 30, 560, 70, t0, t1, -0.2, 1.2);
    const burstPeriod = 6.5;
    const pulse = t => {
        const p = ((t % burstPeriod) + burstPeriod) % burstPeriod;
        return p < 3 && p % 1 < 0.45 ? 1 : 0;
    };
    const square = [];
    for (let i = 0; i <= 4000; i++) {
        const t = t0 + ((t1 - t0) * i) / 4000;
        square.push([a.X(t), a.Y(pulse(t))]);
    }
    svg.text(24, a.y + 40, "the signal:\nbursts of 3 pulses", { size: 12, weight: "bold" });
    svg.polyline(square, { color: C.blue, width: 2 });

    const edges = [];
    for (let k = 0; k * burstPeriod < t1; k++) {
        for (let j = 0; j < 3 && k * burstPeriod + j < t1; j++) {
            edges.push(k * burstPeriod + j);
        }
    }
    const triggerMark = (x, y, color) => svg.polygon([[x - 6, y - 12], [x + 6, y - 12], [x, y]], { fill: color });

    // with the holdoff
    const y1 = 160;
    svg.text(24, y1 - 2, "with a holdoff:", { size: 12, weight: "bold" });
    svg.text(24, y1 + 14, "the first pulse\nof each burst", { size: 12, color: C.muted });
    const holdoffLength = 4;
    let blockedUntil = -1;
    for (const t of edges) {
        if (t >= blockedUntil) {
            triggerMark(a.X(t), y1 - 6, C.green);
            svg.rect(a.X(t), y1 + 2, a.X(holdoffLength) - a.X(0), 14, { fill: C.purpleFill, stroke: C.purple, rx: 3 });
            svg.text(a.X(t) + 6, y1 + 13, "holdoff", { size: 11, color: C.purple });
            blockedUntil = t + holdoffLength;
        }
    }

    // without it
    const y2 = 242;
    svg.text(24, y2 - 2, "without a holdoff:", { size: 12, weight: "bold" });
    svg.text(24, y2 + 14, "any pulse, so the\npicture jumps", { size: 12, color: C.muted });
    for (const t of edges) {
        triggerMark(a.X(t), y2 - 6, C.red);
    }
    for (const t of edges) {
        svg.line(a.X(t), a.y + a.h, a.X(t), y2 - 18, { color: C.grid, dash: "2 3" });
    }
    svg.text(a.X(t0), 290, "A mark is a trigger. The holdoff is a bit longer than a burst.", { size: 12, color: C.muted });
    return svg;
}

function triggerInterpolation() {
    const svg = new Svg(620, 280);
    const a = area(50, 30, 520, 190, 0, 8, -1.2, 1.2);
    // the signal crosses the level at 3.45: sample 3 is below it, sample 4 above
    const signal = t => Math.sin(((t - 3.227) * Math.PI) / 7);
    const level = 0.1;
    svg.line(a.X(0), a.Y(level), a.X(8), a.Y(level), { color: C.orange, dash: "6 4", width: 1.5 });
    svg.text(a.X(8) - 2, a.Y(level) - 8, "level", { anchor: "end", size: 12, color: C.orange, weight: "bold" });
    svg.polyline(curve(a, signal, 0, 8), { color: "#a8c2ea", width: 1.5 });
    for (let i = 0; i <= 8; i++) {
        svg.line(a.X(i), a.y + a.h, a.X(i), a.y + a.h + 6, { color: C.muted });
        dot(svg, a.X(i), a.Y(signal(i)), C.blue, 4.5);
    }
    const below = 3;
    const v0 = signal(below);
    const v1 = signal(below + 1);
    const t = below + (level - v0) / (v1 - v0);
    svg.line(a.X(below), a.Y(v0), a.X(below + 1), a.Y(v1), { color: C.green, width: 1.5, dash: "3 2" });
    svg.circle(a.X(t), a.Y(level), 7, { stroke: C.green, width: 3 });
    svg.text(a.X(t) - 12, a.Y(level) - 24, "the trigger point,\nbetween two samples", { anchor: "end", size: 12, color: C.green });
    // below the level right of sample 4 the signal is high: free room
    svg.arrow(a.X(below + 1) + 22, a.Y(level) + 18, a.X(below + 1) + 5, a.Y(v1) + 6, { color: C.text, width: 1 });
    svg.text(a.X(below + 1) + 26, a.Y(level) + 26, "the first sample above the level:\nup to one sample later", { size: 12, color: C.text });
    svg.text(a.X(0), a.y + a.h + 26, "The scope computes where between the two samples the signal crossed the level.", { size: 12, color: C.muted });
    svg.text(a.X(0), a.y + a.h + 44, "Without that, each capture would be up to a sample off, and the trace would shake (jitter).", { size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// 10. Run, Stop, Single and the sweep

function deadTime() {
    const svg = new Svg(760, 230);
    const a = area(40, 40, 680, 80, 0, 20, -1.3, 1.3);
    // in the second dead time (8.6 .. 12.2), on top of a peak
    const glitchAt = 10.25;
    const signal = t => Math.sin(2 * Math.PI * t * 0.9) + (Math.abs(t - glitchAt) < 0.06 ? 1.2 : 0);
    svg.polyline(curve(a, signal, 0, 20, 3000), { color: C.blue, width: 1.6 });
    svg.text(a.X(glitchAt) + 8, a.Y(2.0) + 4, "a glitch", { size: 12, color: C.red });

    const y = 150;
    const capture = 2.2;
    const dead = 3.6;
    for (let t = 0.6, k = 0; t < 20; t += capture + dead, k++) {
        svg.box(a.X(t), y, a.X(capture) - a.X(0), 26, "capture", { fill: C.blueFill, stroke: C.blue, size: 12 });
        const end = Math.min(20, t + capture + dead);
        if (t + capture < 20) {
            svg.box(a.X(t + capture), y, a.X(end) - a.X(t + capture), 26, "dead time", { fill: C.grayFill, stroke: C.gray, size: 12, color: C.muted });
        }
    }
    svg.line(a.X(glitchAt), a.Y(1.3), a.X(glitchAt), y, { color: C.red, dash: "3 3" });
    svg.text(a.X(glitchAt) + 6, y + 44, "it comes in the dead time: the scope doesn't see it", { size: 12, color: C.red });
    svg.text(40, 220, "After each capture the scope reads the record and makes the traces. The captures in a second are the waveforms per second.", { size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// 12. From the record to the screen

function recordToPoints() {
    const svg = new Svg(760, 320);

    title(svg, 30, 32, "Many samples for each point");
    const columns = 12;
    const perColumn = 40;
    const x0 = 44;
    const width = 300;
    const step = width / columns;
    const noise = noiseSequence(columns * perColumn, 3);
    const yMid = 150;
    for (let c = 0; c < columns; c++) {
        let min = Infinity;
        let max = -Infinity;
        for (let s = 0; s < perColumn; s++) {
            const t = c + s / perColumn;
            const v = 55 * Math.sin(t * 2.3) * 0.6 + 35 * Math.sin(t * 19.7) + 6 * noise[c * perColumn + s];
            min = Math.min(min, v);
            max = Math.max(max, v);
            dot(svg, x0 + c * step + (s / perColumn) * step, yMid - v, "#a8c2ea", 1.3);
        }
        const x = x0 + c * step + step / 2;
        svg.line(x, yMid - max, x, yMid - min, { color: C.blue, width: 4, cap: "round" });
        svg.line(x0 + c * step, 76, x0 + c * step, 230, { color: C.grid });
    }
    svg.text(x0, 256, "The dots are the samples, 40 for each point.", { size: 12, color: C.muted });
    svg.text(x0, 274, "Each point is a line from their min to their max:", { size: 12, color: C.muted });
    svg.text(x0, 292, "no sample is lost on the screen.", { size: 12, color: C.muted });

    title(svg, 410, 32, "Few samples: 5 in a period");
    const a = area(420, 60, 310, 170, 0, 2, -1.2, 1.2);
    svg.line(a.X(0), a.Y(0), a.X(2), a.Y(0), { color: C.grid });
    const samples = [];
    for (let i = 0; i <= 10; i++) {
        samples.push([a.X(i / 5), a.Y(Math.sin((2 * Math.PI * i) / 5 + 0.4))]);
    }
    svg.polyline(samples, { color: C.gray, width: 1.5, dash: "5 3" });
    svg.polyline(curve(a, t => Math.sin(2 * Math.PI * t + 0.4), 0, 2), { color: C.blue, width: 2.5 });
    samples.forEach(([x, y]) => svg.circle(x, y, 4.5, { fill: C.orange, stroke: "#ffffff", width: 1.5 }));
    svg.line(420, 256, 446, 256, { color: C.gray, width: 1.5, dash: "5 3" });
    svg.text(452, 260, "straight lines between the samples", { size: 12 });
    svg.line(420, 278, 446, 278, { color: C.blue, width: 2.5 });
    svg.text(452, 282, "sin(x)/x: the smooth signal through them", { size: 12 });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// 13. The measurements

function measurements() {
    const svg = new Svg(760, 380);
    const a = area(80, 50, 520, 260, 0, 2.1, -0.32, 1.32);
    const smooth = u => (u <= 0 ? 0 : u >= 1 ? 1 : u * u * (3 - 2 * u));
    const rise0 = 0.06;
    const rise1 = 0.2;
    const fall0 = 0.56;
    const fall1 = 0.7;
    const ring = (p, start) => (p < start ? 0 : 0.17 * Math.exp(-(p - start) / 0.05) * Math.cos((2 * Math.PI * (p - start)) / 0.09));
    const signal = t => {
        const p = ((t % 1) + 1) % 1;
        if (p < fall0) {
            return smooth((p - rise0) / (rise1 - rise0)) + ring(p, rise1);
        }
        return 1 - smooth((p - fall0) / (fall1 - fall0)) - ring(p, fall1);
    };
    const t0 = 0.02;
    svg.polyline(curve(a, signal, t0, 2.1, 2000), { color: C.blue, width: 2.5 });

    // the levels
    const points = curve(a, signal, t0, 2.1, 4000).map(([, y]) => y);
    const yMax = Math.min(...points);
    const yMin = Math.max(...points);
    const levels = [
        ["Vmax", yMax, C.red],
        ["Vtop", a.Y(1), C.green],
        ["middle level", a.Y(0.5), C.orange],
        ["Vbase", a.Y(0), C.green],
        ["Vmin", yMin, C.red],
    ];
    for (const [name, y, color] of levels) {
        svg.line(a.X(t0), y, 640, y, { color, dash: "4 3", width: 1 });
        svg.text(646, y, name, { baseline: "middle", size: 12, color, weight: "bold" });
    }
    svg.dimV(56, a.Y(1), a.Y(0), "Vamp", { left: true, color: C.green, labelColor: C.green });
    svg.dimV(28, yMax, yMin, "", { color: C.red });
    svg.text(24, yMin + 20, "Vpp", { size: 12, color: C.red, weight: "bold" });

    // the times, at the middle level
    const mid = level => {
        const list = [];
        let prev = signal(t0);
        for (let i = 1; i <= 8000; i++) {
            const t = t0 + ((2.1 - t0) * i) / 8000;
            const v = signal(t);
            if ((prev - level) * (v - level) < 0 && Math.abs(v - prev) > 0.0001) {
                list.push(t);
            }
            prev = v;
        }
        return list;
    };
    // the middle crossings without the ringing: the edges only
    const crossings = mid(0.5).filter((t, i, list) => i == 0 || t - list[i - 1] > 0.1);
    const [r1, f1, r2] = crossings;
    svg.dim(a.X(r1), a.X(f1), a.Y(0.5) - 12, "+Width", { color: C.purple, labelColor: C.purple, size: 12 });
    svg.dim(a.X(f1), a.X(r2), a.Y(0.5) - 12, "−Width", { color: C.purple, labelColor: C.purple, size: 12 });
    svg.dim(a.X(r1), a.X(r2), yMin + 26, "Period", { below: true, color: C.text, labelColor: C.text, size: 12 });

    // the rise time on the second edge
    const edge = mid(0.1).concat(mid(0.9)).filter(t => t > 1 && t < 1.25).sort();
    const [e10, e90] = edge;
    for (const [level, label] of [[0.1, "10 %"], [0.9, "90 %"]]) {
        svg.line(a.X(1 + 0.0), a.Y(level), a.X(1.3), a.Y(level), { color: C.teal, width: 1, dash: "2 2" });
        svg.text(a.X(1.3) + 4, a.Y(level), label, { baseline: "middle", size: 11, color: C.teal });
    }
    // the rise time between the Vbase and the Vmin lines
    const riseY = (a.Y(0) + yMin) / 2;
    svg.line(a.X(e10), a.Y(0.1), a.X(e10), riseY + 4, { color: C.teal, width: 1 });
    svg.line(a.X(e90), a.Y(0.9), a.X(e90), riseY + 4, { color: C.teal, width: 1 });
    svg.dim(a.X(e10), a.X(e90), riseY, "", { color: C.teal, ticks: false });
    svg.text(a.X(e90) + 8, riseY, "Rise: 10 % to 90 %", { baseline: "middle", size: 11, color: C.teal, halo: true });

    svg.text(80, 362,"Vtop and Vbase are where the signal stays, Vmax and Vmin include the overshoot. The times are taken at the middle level.", { size: 12, color: C.muted });
    return svg;
}

////////////////////////////////////////////////////////////////////////////////
// 15. Who does what in the hardware

function hardwareSplit() {
    const svg = new Svg(760, 330);
    const y = 50;
    const h = 196;
    const boxes = [
        { x: 24, w: 150, title: "Front end, ADC", fill: C.blueFill, stroke: "#9ebcec", lines: ["coupling", "V/div, offset", "filters", "50 M samples", "in a second"] },
        { x: 214, w: 220, title: "FPGA: at the speed\nof the ADC", fill: C.greenFill, stroke: "#9fd3ae", lines: ["decimation and the modes", "the writes to the memory,", "in a ring", "the trigger: level, hysteresis,", "holdoff, coupling", "roll mode"] },
        { x: 474, w: 262, title: "MCU: at its own speed", fill: C.purpleFill, stroke: "#c3aef0", lines: ["the settings: sample rate, record", "arms, reads the record", "the trigger point between samples", "the 601 points of each trace", "averages, measurements, autoscale", "SCPI commands, the pages (BB3+)"] },
    ];
    for (const b of boxes) {
        svg.rect(b.x, y, b.w, h, { fill: b.fill, stroke: b.stroke, rx: 8 });
        svg.text(b.x + 12, y + 24, b.title, { weight: "bold", size: 14 });
        const top = b.title.includes("\n") ? y + 70 : y + 52;
        b.lines.forEach((line, i) => svg.text(b.x + 12, top + i * 20, line, { size: 12 }));
    }
    // the line between the two parts in the Demo Scope, under the arrows
    svg.line(454, 30, 454, 300, { color: C.red, width: 2, dash: "6 4" });
    svg.text(454, 24, "src/hw.h", { anchor: "middle", size: 12, color: C.red, weight: "bold", mono: true });

    svg.arrow(176, y + h / 2, 212, y + h / 2, { color: C.muted, width: 1.5 });
    svg.arrow(436, y + h / 2 - 16, 472, y + h / 2 - 16, { color: C.muted, width: 1.5 });
    svg.arrow(472, y + h / 2 + 16, 436, y + h / 2 + 16, { color: C.muted, width: 1.5 });
    svg.text(454, y + h / 2 - 24, "record", { anchor: "middle", size: 11, color: C.muted, halo: true });
    svg.text(454, y + h / 2 + 34, "settings", { anchor: "middle", size: 11, color: C.muted, halo: true });
    svg.dim(24, 434, 270, "in the Demo Scope: src/simulator/hw_sim.c", { below: true, size: 12, labelColor: C.text });
    svg.dim(474, 736, 270, "src/*.c, as on a board", { below: true, size: 12, labelColor: C.text });
    return svg;
}

const IMAGES = {
    "scope-screen.svg": scopeScreen,
    "signal-path.svg": signalPath,
    "coupling.svg": coupling,
    "clipping.svg": clipping,
    "bandwidth.svg": bandwidth,
    "resolution.svg": resolution,
    "decimation.svg": decimation,
    "sample-rate.svg": sampleRate,
    "aliasing.svg": aliasing,
    "acquisition-modes.svg": acquisitionModes,
    "trigger.svg": trigger,
    "hysteresis.svg": hysteresis,
    "holdoff.svg": holdoff,
    "trigger-interpolation.svg": triggerInterpolation,
    "dead-time.svg": deadTime,
    "record-to-points.svg": recordToPoints,
    "measurements.svg": measurements,
    "hardware-split.svg": hardwareSplit,
};

for (const [name, make] of Object.entries(IMAGES)) {
    write(DIR, name, make());
}
console.log(`${Object.keys(IMAGES).length} pictures in ${DIR}`);
