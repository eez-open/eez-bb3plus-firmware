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

// Drawing helpers for the SVG illustrations of the documentation. Each picture
// is a white card, so it reads the same on a light and on a dark page (GitHub,
// the VS Code Markdown preview).

import fs from "node:fs";
import path from "node:path";

const FONT = "'Segoe UI', Helvetica, Arial, sans-serif";
const MONO = "Consolas, 'Cascadia Mono', Menlo, monospace";

export const C = {
    text: "#1f2328",
    muted: "#59636e",
    border: "#d1d9e0",
    grid: "#e3e8ed",
    axis: "#8c959f",
    paper: "#ffffff",
    fill: "#f3f5f7",

    blue: "#2563c9",
    orange: "#e0731a",
    green: "#2a9349",
    purple: "#7d4fd6",
    red: "#d1242f",
    teal: "#15899a",
    yellow: "#c08f00",
    gray: "#8c959f",

    blueFill: "#dde9fb",
    orangeFill: "#fde8d4",
    greenFill: "#dcf1e2",
    purpleFill: "#ebe3fb",
    redFill: "#fbe0e2",
    tealFill: "#d5eff2",
    yellowFill: "#fbf0c9",
    grayFill: "#eceff2",

    // the screen of a scope
    screen: "#121820",
    screenGrid: "#323d4a",
    screenAxis: "#5b6b7e",
    ch1: "#f2cf3a",
    ch2: "#45c8d6",
    ch3: "#e36fb1",
    ch4: "#76a9ff",
    trigger: "#ff9b45",
};

// a number for the file: at most one decimal
export function n(value) {
    const rounded = Math.round(value * 10) / 10;
    return Object.is(rounded, -0) ? "0" : String(rounded);
}

function esc(text) {
    return String(text).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
}

function attrs(list) {
    return list
        .filter(([, value]) => value !== undefined && value !== null && value !== false)
        .map(([name, value]) => ` ${name}="${typeof value == "number" ? n(value) : esc(value)}"`)
        .join("");
}

export class Svg {
    constructor(width, height) {
        this.width = width;
        this.height = height;
        this.parts = [];
    }

    add(markup) {
        this.parts.push(markup);
        return this;
    }

    // o: size, color, anchor (start, middle, end), weight, italic, mono,
    // baseline (middle: y is the middle of the text), halo (a white outline,
    // so the text reads over a line). "\n" starts a new line.
    text(x, y, content, o = {}) {
        const size = o.size || 13;
        const lines = String(content).split("\n");
        const lineHeight = size * 1.3;
        let top = y;
        if (o.baseline == "middle") {
            top = y + size * 0.35 - ((lines.length - 1) * lineHeight) / 2;
        }
        const a = attrs([
            ["x", x],
            ["y", top],
            ["font-size", size],
            ["fill", o.color || C.text],
            ["text-anchor", o.anchor && o.anchor != "start" ? o.anchor : undefined],
            ["font-weight", o.weight],
            ["font-style", o.italic ? "italic" : undefined],
            ["font-family", o.mono ? MONO : undefined],
            ["stroke", o.halo ? C.paper : undefined],
            ["stroke-width", o.halo ? 4 : undefined],
            ["stroke-linejoin", o.halo ? "round" : undefined],
            ["paint-order", o.halo ? "stroke" : undefined],
        ]);
        if (lines.length == 1) {
            return this.add(`<text${a}>${esc(content)}</text>`);
        }
        const spans = lines.map((line, i) => `<tspan x="${n(x)}"${i > 0 ? ` dy="${n(lineHeight)}"` : ""}>${esc(line)}</tspan>`);
        return this.add(`<text${a}>${spans.join("")}</text>`);
    }

    line(x1, y1, x2, y2, o = {}) {
        return this.add(`<line${attrs([
            ["x1", x1], ["y1", y1], ["x2", x2], ["y2", y2],
            ["stroke", o.color || C.text],
            ["stroke-width", o.width || 1],
            ["stroke-dasharray", o.dash],
            ["stroke-linecap", o.cap],
            ["opacity", o.opacity],
        ])}/>`);
    }

    rect(x, y, w, h, o = {}) {
        return this.add(`<rect${attrs([
            ["x", x], ["y", y], ["width", w], ["height", h],
            ["rx", o.rx],
            ["fill", o.fill || "none"],
            ["stroke", o.stroke],
            ["stroke-width", o.stroke ? o.width || 1 : undefined],
            ["stroke-dasharray", o.dash],
            ["opacity", o.opacity],
        ])}/>`);
    }

    circle(cx, cy, r, o = {}) {
        return this.add(`<circle${attrs([
            ["cx", cx], ["cy", cy], ["r", r],
            ["fill", o.fill || "none"],
            ["stroke", o.stroke],
            ["stroke-width", o.stroke ? o.width || 1 : undefined],
            ["opacity", o.opacity],
        ])}/>`);
    }

    path(d, o = {}) {
        return this.add(`<path${attrs([
            ["d", d],
            ["fill", o.fill || "none"],
            ["stroke", o.color === null ? undefined : o.color || C.text],
            ["stroke-width", o.color === null ? undefined : o.width || 1.5],
            ["stroke-dasharray", o.dash],
            ["stroke-linejoin", "round"],
            ["stroke-linecap", o.cap],
            ["opacity", o.opacity],
        ])}/>`);
    }

    // points: [[x, y], ...]
    polyline(points, o = {}) {
        return this.path(polylinePath(points), o);
    }

    polygon(points, o = {}) {
        return this.path(polylinePath(points) + " Z", { color: null, ...o });
    }

    // a line with an arrow head at (x2, y2), and at (x1, y1) too with o.both
    arrow(x1, y1, x2, y2, o = {}) {
        const color = o.color || C.text;
        const width = o.width || 1.3;
        const size = o.size || 4 + 2.5 * width;
        const angle = Math.atan2(y2 - y1, x2 - x1);
        const head = (x, y, a) => {
            const back = [x - size * Math.cos(a), y - size * Math.sin(a)];
            const side = size * 0.45;
            return [
                [x, y],
                [back[0] + side * Math.sin(a), back[1] - side * Math.cos(a)],
                [back[0] - side * Math.sin(a), back[1] + side * Math.cos(a)],
            ];
        };
        // the line ends inside the head, so its end doesn't show around the tip
        const inset = size * 0.7;
        const sx = o.both ? x1 + inset * Math.cos(angle) : x1;
        const sy = o.both ? y1 + inset * Math.sin(angle) : y1;
        this.line(sx, sy, x2 - inset * Math.cos(angle), y2 - inset * Math.sin(angle), { color, width, dash: o.dash });
        this.polygon(head(x2, y2, angle), { fill: color });
        if (o.both) {
            this.polygon(head(x1, y1, angle + Math.PI), { fill: color });
        }
        return this;
    }

    // a rectangle with a centered text. o: fill, stroke, rx, size, color, weight
    box(x, y, w, h, label, o = {}) {
        this.rect(x, y, w, h, { fill: o.fill || C.fill, stroke: o.stroke || C.border, rx: o.rx === undefined ? 6 : o.rx, width: o.width, dash: o.dash });
        if (label) {
            this.text(x + w / 2, y + h / 2, label, { anchor: "middle", baseline: "middle", size: o.size || 13, color: o.color, weight: o.weight, mono: o.mono });
        }
        return this;
    }

    // a horizontal dimension from x1 to x2 at y, with the label above it
    // (o.below: under it)
    dim(x1, x2, y, label, o = {}) {
        const color = o.color || C.muted;
        this.arrow(x1, y, x2, y, { color, width: 1, both: true, size: 6 });
        if (o.ticks !== false) {
            this.line(x1, y - 5, x1, y + 5, { color, width: 1 });
            this.line(x2, y - 5, x2, y + 5, { color, width: 1 });
        }
        if (label) {
            this.text((x1 + x2) / 2, o.below ? y + 16 : y - 6, label, { anchor: "middle", size: o.size || 12, color: o.labelColor || color });
        }
        return this;
    }

    // a vertical dimension from y1 to y2 at x, with the label right of it
    // (o.left: left of it)
    dimV(x, y1, y2, label, o = {}) {
        const color = o.color || C.muted;
        this.arrow(x, y1, x, y2, { color, width: 1, both: true, size: 6 });
        if (o.ticks !== false) {
            this.line(x - 5, y1, x + 5, y1, { color, width: 1 });
            this.line(x - 5, y2, x + 5, y2, { color, width: 1 });
        }
        if (label) {
            this.text(o.left ? x - 8 : x + 8, (y1 + y2) / 2, label, { anchor: o.left ? "end" : "start", baseline: "middle", size: o.size || 12, color: o.labelColor || color });
        }
        return this;
    }

    toString() {
        return [
            `<svg xmlns="http://www.w3.org/2000/svg" width="${this.width}" height="${this.height}" viewBox="0 0 ${this.width} ${this.height}" font-family="${FONT}">`,
            `<rect x="0.5" y="0.5" width="${this.width - 1}" height="${this.height - 1}" rx="8" fill="${C.paper}" stroke="${C.border}"/>`,
            ...this.parts,
            "</svg>",
            "",
        ].join("\n");
    }
}

export function polylinePath(points) {
    return points.map(([x, y], i) => `${i == 0 ? "M" : "L"}${n(x)} ${n(y)}`).join(" ");
}

// A plot area: X and Y map the values to the picture.
export function area(x, y, w, h, xMin, xMax, yMin, yMax) {
    return {
        x, y, w, h,
        X: v => x + ((v - xMin) / (xMax - xMin)) * w,
        Y: v => y + h - ((v - yMin) / (yMax - yMin)) * h,
    };
}

// The points of fn(v) for v from v0 to v1, in the plot area a.
export function curve(a, fn, v0, v1, count = 400) {
    const points = [];
    for (let i = 0; i <= count; i++) {
        const v = v0 + ((v1 - v0) * i) / count;
        points.push([a.X(v), a.Y(fn(v))]);
    }
    return points;
}

// The grid of a scope: nx × ny divisions. o.dark: the colors of a scope
// screen, else a light grid. o.ticks: the ticks on the middle lines.
export function grid(svg, x, y, w, h, nx, ny, o = {}) {
    const lineColor = o.dark ? C.screenGrid : C.grid;
    const axisColor = o.dark ? C.screenAxis : "#c4ccd4";
    svg.rect(x, y, w, h, { fill: o.dark ? C.screen : "#ffffff", stroke: o.dark ? C.screenAxis : C.border });
    for (let i = 1; i < nx; i++) {
        const gx = x + (w * i) / nx;
        const middle = i * 2 == nx;
        svg.line(gx, y, gx, y + h, { color: middle ? axisColor : lineColor, width: 1, dash: middle ? undefined : "2 3" });
    }
    for (let j = 1; j < ny; j++) {
        const gy = y + (h * j) / ny;
        const middle = j * 2 == ny;
        svg.line(x, gy, x + w, gy, { color: middle ? axisColor : lineColor, width: 1, dash: middle ? undefined : "2 3" });
    }
    if (o.ticks !== false) {
        const cx = x + w / 2;
        const cy = y + h / 2;
        for (let i = 0; i <= nx * 5; i++) {
            const tx = x + (w * i) / (nx * 5);
            svg.line(tx, cy - 3, tx, cy + 3, { color: axisColor, width: 1 });
        }
        for (let j = 0; j <= ny * 5; j++) {
            const ty = y + (h * j) / (ny * 5);
            svg.line(cx - 3, ty, cx + 3, ty, { color: axisColor, width: 1 });
        }
    }
}

// A marker at the edge of a scope screen, as the ScopeChart widget draws it:
// side left, right or top, with a short label.
export function marker(svg, side, x, y, color, label) {
    const s = 9;
    let points;
    let tx;
    let ty;
    if (side == "left") {
        points = [[x - 2 * s, y - s], [x - 4, y - s], [x, y], [x - 4, y + s], [x - 2 * s, y + s]];
        tx = x - s - 2;
        ty = y;
    } else if (side == "right") {
        points = [[x + 2 * s, y - s], [x + 4, y - s], [x, y], [x + 4, y + s], [x + 2 * s, y + s]];
        tx = x + s + 2;
        ty = y;
    } else {
        points = [[x - s, y - 2 * s], [x + s, y - 2 * s], [x + s, y - 4], [x, y], [x - s, y - 4]];
        tx = x;
        ty = y - s - 2;
    }
    svg.polygon(points, { fill: color });
    svg.text(tx, ty, label, { anchor: "middle", baseline: "middle", size: 11, weight: "bold", color: C.screen });
}

export function write(dir, name, svg) {
    fs.writeFileSync(path.join(dir, name), svg.toString());
}
