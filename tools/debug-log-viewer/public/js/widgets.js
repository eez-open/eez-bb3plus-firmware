// UI widgets: virtual list, overview (time distribution of the records),
// chart and histogram. No external libraries.

export function el(tag, attributes, ...children) {
    const element = document.createElement(tag);
    if (attributes) {
        for (const [name, value] of Object.entries(attributes)) {
            if (value === undefined || value === null || value === false) {
                continue;
            }
            if (name === "class") {
                element.className = value;
            } else if (name === "style" && typeof value === "object") {
                Object.assign(element.style, value);
            } else if (name.startsWith("on") && typeof value === "function") {
                element.addEventListener(name.slice(2), value);
            } else if (name === "dataset") {
                Object.assign(element.dataset, value);
            } else {
                element.setAttribute(name, value === true ? "" : value);
            }
        }
    }
    for (const child of children.flat()) {
        if (child === undefined || child === null || child === false) {
            continue;
        }
        element.append(child instanceof Node ? child : String(child));
    }
    return element;
}

export function cssVar(name) {
    return getComputedStyle(document.documentElement).getPropertyValue(name).trim();
}

function setupCanvas(canvas) {
    const dpr = window.devicePixelRatio || 1;
    const width = canvas.clientWidth;
    const height = canvas.clientHeight;
    if (canvas.width !== Math.round(width * dpr) || canvas.height !== Math.round(height * dpr)) {
        canvas.width = Math.round(width * dpr);
        canvas.height = Math.round(height * dpr);
    }
    const ctx = canvas.getContext("2d");
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, width, height);
    return { ctx, width, height };
}

// First index in the sorted array with value >= x.
export function lowerBound(array, x) {
    let lo = 0;
    let hi = array.length;
    while (lo < hi) {
        const mid = (lo + hi) >> 1;
        if (array[mid] < x) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

function niceStep(range, maxTicks) {
    const rough = range / Math.max(1, maxTicks);
    const power = Math.pow(10, Math.floor(Math.log10(rough)));
    for (const multiple of [1, 2, 2.5, 5, 10]) {
        if (multiple * power >= rough) {
            return multiple * power;
        }
    }
    return 10 * power;
}

function formatTick(value, step) {
    const decimals = Math.max(0, -Math.floor(Math.log10(step) + 1e-9));
    return value.toFixed(Math.min(decimals, 9));
}

////////////////////////////////////////////////////////////////////////////////
// Virtual list: only the visible rows exist. For the very long lists the
// scroll height is limited (browsers limit the element height) and scaled.

const MAX_SCROLL_HEIGHT = 8000000;

export class VirtualList {
    constructor(viewport, { rowHeight, createRow, renderRow, onActivate }) {
        this.viewport = viewport;
        this.rowHeight = rowHeight;
        this.createRow = createRow;
        this.renderRow = renderRow;
        this.onActivate = onActivate;
        this.count = 0;
        this.selected = -1;
        this.rows = [];

        this.spacer = el("div", { class: "vl-spacer" });
        viewport.append(this.spacer);

        viewport.addEventListener("scroll", () => this.render());
        viewport.addEventListener("mousedown", event => {
            const row = event.target.closest(".vl-row");
            if (row && row._index !== undefined) {
                this.onActivate(row._index, event);
            }
        });
        new ResizeObserver(() => this.render()).observe(viewport);
    }

    get virtualHeight() {
        return this.count * this.rowHeight;
    }

    get ratio() {
        const total = this.virtualHeight;
        if (total <= MAX_SCROLL_HEIGHT) {
            return 1;
        }
        const viewportHeight = this.viewport.clientHeight;
        return (total - viewportHeight) / (MAX_SCROLL_HEIGHT - viewportHeight);
    }

    setCount(count) {
        this.count = count;
        this.spacer.style.height = `${Math.min(this.virtualHeight, MAX_SCROLL_HEIGHT)}px`;
        this.render();
    }

    // index of the first (partially) visible row and the number of the rows
    getVisibleRange() {
        const virtualTop = this.viewport.scrollTop * this.ratio;
        const first = Math.floor(virtualTop / this.rowHeight);
        return { first, count: Math.ceil(this.viewport.clientHeight / this.rowHeight) };
    }

    render() {
        const viewportHeight = this.viewport.clientHeight;
        const scrollTop = this.viewport.scrollTop;
        const virtualTop = scrollTop * this.ratio;
        const first = Math.floor(virtualTop / this.rowHeight);
        const offset = virtualTop - first * this.rowHeight;
        const numRows = Math.ceil(viewportHeight / this.rowHeight) + 1;

        while (this.rows.length < numRows) {
            const row = this.createRow();
            row.classList.add("vl-row");
            this.viewport.append(row);
            this.rows.push(row);
        }

        for (let k = 0; k < this.rows.length; k++) {
            const row = this.rows[k];
            const index = first + k;
            if (k < numRows && index < this.count) {
                row.style.display = "";
                row.style.transform = `translateY(${scrollTop + k * this.rowHeight - offset}px)`;
                row._index = index;
                this.renderRow(row, index, index === this.selected);
            } else {
                row.style.display = "none";
                row._index = undefined;
            }
        }
    }

    setSelected(index) {
        this.selected = index;
        this.render();
    }

    // align: "nearest" (only if not visible), "center", "top" or "bottom"
    scrollToIndex(index, align = "nearest") {
        if (index < 0 || index >= this.count) {
            return;
        }
        const viewportHeight = this.viewport.clientHeight;
        const ratio = this.ratio;
        const virtualTop = this.viewport.scrollTop * ratio;
        const rowTop = index * this.rowHeight;
        let target;
        if (align === "nearest") {
            if (rowTop < virtualTop) {
                target = rowTop;
            } else if (rowTop + this.rowHeight > virtualTop + viewportHeight) {
                target = rowTop + this.rowHeight - viewportHeight;
            } else {
                return;
            }
        } else if (align === "center") {
            target = rowTop - (viewportHeight - this.rowHeight) / 2;
        } else if (align === "bottom") {
            target = rowTop + this.rowHeight - viewportHeight;
        } else {
            target = rowTop;
        }
        this.viewport.scrollTop = Math.max(0, target) / ratio;
        this.render();
    }

    isScrolledToEnd() {
        const viewport = this.viewport;
        return viewport.scrollTop + viewport.clientHeight >= viewport.scrollHeight - this.rowHeight;
    }

    scrollToEnd() {
        this.viewport.scrollTop = this.viewport.scrollHeight;
        this.render();
    }
}

////////////////////////////////////////////////////////////////////////////////
// Overview: number of the records in time (all and the filtered ones, the
// errors and warnings marked), the visible part of the list and the time
// range filter. Click jumps to the time, drag selects the time range,
// double click clears it.

export class Overview {
    constructor(canvas, { onJump, onRange, formatTime }) {
        this.canvas = canvas;
        this.onJump = onJump;
        this.onRange = onRange;
        this.formatTime = formatTime;
        this.t0 = 0;
        this.t1 = 1;
        this.buckets = null;
        this.view = null;
        this.range = null;
        this.drag = null;

        canvas.addEventListener("mousedown", event => {
            this.drag = { x0: event.offsetX, x1: event.offsetX };
        });
        canvas.addEventListener("mousemove", event => {
            if (this.drag) {
                this.drag.x1 = event.offsetX;
                this.draw();
            }
            canvas.title = this.buckets ? this.formatTime(this.xToT(event.offsetX)) : "";
        });
        window.addEventListener("mouseup", event => {
            if (!this.drag) {
                return;
            }
            const drag = this.drag;
            this.drag = null;
            const x1 = event.target === canvas ? event.offsetX : drag.x1;
            if (Math.abs(x1 - drag.x0) < 4) {
                this.onJump(this.xToT(drag.x0));
            } else {
                const ta = this.xToT(Math.min(drag.x0, x1));
                const tb = this.xToT(Math.max(drag.x0, x1));
                this.onRange([ta, tb]);
            }
            this.draw();
        });
        canvas.addEventListener("dblclick", () => this.onRange(null));
        new ResizeObserver(() => this.draw()).observe(canvas);
    }

    xToT(x) {
        const width = this.canvas.clientWidth || 1;
        return this.t0 + (Math.min(Math.max(x, 0), width) / width) * (this.t1 - this.t0);
    }

    tToX(t) {
        return ((t - this.t0) / (this.t1 - this.t0 || 1)) * this.canvas.clientWidth;
    }

    // records: all, filtered: indexes of the shown records
    setData(records, filtered, t0, t1) {
        this.records = records;
        this.filtered = filtered;
        this.t0 = t0;
        this.t1 = t1 > t0 ? t1 : t0 + 1;
        this.buckets = null;
        this.draw();
    }

    computeBuckets(numBuckets) {
        const total = new Uint32Array(numBuckets);
        const shown = new Uint32Array(numBuckets);
        const errors = new Uint8Array(numBuckets);
        const scale = numBuckets / (this.t1 - this.t0);
        const bucketOf = t => Math.min(numBuckets - 1, Math.max(0, Math.floor((t - this.t0) * scale)));
        for (const r of this.records) {
            total[bucketOf(r._t)]++;
        }
        for (const i of this.filtered) {
            const r = this.records[i];
            const b = bucketOf(r._t);
            shown[b]++;
            if (r.sev === "error") {
                errors[b] = 2;
            } else if (r.sev === "warning" && errors[b] < 1) {
                errors[b] = 1;
            }
        }
        let max = 1;
        for (const n of total) {
            if (n > max) max = n;
        }
        this.buckets = { numBuckets, total, shown, errors, max };
    }

    setView(t0, t1) {
        this.view = [t0, t1];
        this.draw();
    }

    setRange(range) {
        this.range = range;
        this.draw();
    }

    draw() {
        const { ctx, width, height } = setupCanvas(this.canvas);
        if (!this.records || !this.records.length) {
            return;
        }
        const BAR = 2;
        const numBuckets = Math.max(1, Math.floor(width / BAR));
        if (!this.buckets || this.buckets.numBuckets !== numBuckets) {
            this.computeBuckets(numBuckets);
        }
        const { total, shown, errors, max } = this.buckets;
        const scale = (height - 4) / Math.log1p(max);

        ctx.fillStyle = cssVar("--overview-all");
        for (let b = 0; b < numBuckets; b++) {
            if (total[b]) {
                const h = Math.max(1, Math.log1p(total[b]) * scale);
                ctx.fillRect(b * BAR, height - h, BAR, h);
            }
        }
        ctx.fillStyle = cssVar("--accent");
        for (let b = 0; b < numBuckets; b++) {
            if (shown[b]) {
                const h = Math.max(1, Math.log1p(shown[b]) * scale);
                ctx.fillRect(b * BAR, height - h, BAR, h);
            }
        }
        const errorColor = cssVar("--error");
        const warningColor = cssVar("--warning");
        for (let b = 0; b < numBuckets; b++) {
            if (errors[b]) {
                ctx.fillStyle = errors[b] === 2 ? errorColor : warningColor;
                ctx.fillRect(b * BAR, 0, BAR, 3);
            }
        }

        if (this.range) {
            const x0 = this.tToX(this.range[0]);
            const x1 = this.tToX(this.range[1]);
            ctx.fillStyle = cssVar("--range");
            ctx.fillRect(0, 0, x0, height);
            ctx.fillRect(x1, 0, width - x1, height);
        }

        if (this.view) {
            const x0 = this.tToX(this.view[0]);
            const x1 = Math.max(x0 + 2, this.tToX(this.view[1]));
            ctx.strokeStyle = cssVar("--fg");
            ctx.lineWidth = 1;
            ctx.strokeRect(x0 + 0.5, 0.5, x1 - x0 - 1, height - 1);
        }

        if (this.drag) {
            ctx.fillStyle = cssVar("--selection");
            const x0 = Math.min(this.drag.x0, this.drag.x1);
            ctx.fillRect(x0, 0, Math.abs(this.drag.x1 - this.drag.x0), height);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Chart: series of points (x sorted), zoom (wheel), pan (drag), reset
// (double click), the point under the mouse in the tooltip, click calls
// onClick with the series and the point index.

const SERIES_COLORS = ["--series-1", "--series-2", "--series-3", "--series-4", "--series-5", "--series-6"];

export class Chart {
    constructor(canvas, { onClick, formatX, formatY } = {}) {
        this.canvas = canvas;
        this.onClick = onClick;
        this.formatX = formatX ?? (x => x.toPrecision(6));
        this.formatY = formatY ?? (y => String(Number(y.toPrecision(6))));
        this.series = [];
        this.xView = null;
        this.mouse = null;
        this.drag = null;

        canvas.addEventListener("wheel", event => {
            if (!this.xView) {
                return;
            }
            event.preventDefault();
            const plot = this.plot;
            const x = this.pxToX(event.offsetX);
            const factor = Math.pow(1.2, Math.sign(event.deltaY));
            const [x0, x1] = this.xView;
            let nx0 = x - (x - x0) * factor;
            let nx1 = x + (x1 - x) * factor;
            const [dx0, dx1] = this.dataRange;
            if (nx1 - nx0 >= dx1 - dx0) {
                nx0 = dx0;
                nx1 = dx1;
            }
            if (nx1 - nx0 > 1e-12 && plot) {
                this.xView = [nx0, nx1];
                this.draw();
            }
        }, { passive: false });

        canvas.addEventListener("mousedown", event => {
            this.drag = { x: event.offsetX, view: this.xView, moved: false };
        });
        canvas.addEventListener("mousemove", event => {
            this.mouse = { x: event.offsetX, y: event.offsetY };
            if (this.drag && this.xView) {
                const dx = event.offsetX - this.drag.x;
                if (Math.abs(dx) > 2) {
                    this.drag.moved = true;
                }
                if (this.drag.moved) {
                    const [x0, x1] = this.drag.view;
                    const shift = (dx / this.plot.width) * (x1 - x0);
                    this.xView = [x0 - shift, x1 - shift];
                }
            }
            this.draw();
        });
        canvas.addEventListener("mouseleave", () => {
            this.mouse = null;
            this.draw();
        });
        window.addEventListener("mouseup", () => {
            if (this.drag && !this.drag.moved && this.hover) {
                this.onClick?.(this.hover.series, this.hover.index);
            }
            this.drag = null;
        });
        canvas.addEventListener("dblclick", () => {
            this.resetView();
        });
        new ResizeObserver(() => this.draw()).observe(canvas);
    }

    // series: [{name, x: number[], y: number[], step}]
    setSeries(series, { keepView = false } = {}) {
        this.series = series;
        let dx0 = Infinity;
        let dx1 = -Infinity;
        for (const s of series) {
            if (s.x.length) {
                dx0 = Math.min(dx0, s.x[0]);
                dx1 = Math.max(dx1, s.x[s.x.length - 1]);
            }
        }
        if (dx0 === Infinity) {
            dx0 = 0;
            dx1 = 1;
        } else if (dx1 === dx0) {
            dx0 -= 0.5;
            dx1 += 0.5;
        }
        this.dataRange = [dx0, dx1];
        if (!keepView || !this.xView) {
            this.xView = [dx0, dx1];
        }
        this.draw();
    }

    resetView() {
        if (this.dataRange) {
            this.xView = [...this.dataRange];
            this.draw();
        }
    }

    pxToX(px) {
        const plot = this.plot;
        const [x0, x1] = this.xView;
        return x0 + ((px - plot.left) / plot.width) * (x1 - x0);
    }

    draw() {
        const { ctx, width, height } = setupCanvas(this.canvas);
        const plot = { left: 64, top: 10, width: Math.max(10, width - 64 - 12), height: Math.max(10, height - 10 - 26) };
        this.plot = plot;
        this.hover = null;
        if (!this.xView) {
            return;
        }

        const [x0, x1] = this.xView;
        const xScale = plot.width / (x1 - x0);

        // y range of the visible points
        let y0 = Infinity;
        let y1 = -Infinity;
        for (const s of this.series) {
            const from = Math.max(0, lowerBound(s.x, x0) - 1);
            const to = Math.min(s.x.length, lowerBound(s.x, x1) + 1);
            for (let i = from; i < to; i++) {
                const y = s.y[i];
                if (Number.isFinite(y)) {
                    if (y < y0) y0 = y;
                    if (y > y1) y1 = y;
                }
            }
        }
        if (y0 === Infinity) {
            y0 = 0;
            y1 = 1;
        } else if (y1 === y0) {
            y0 -= Math.abs(y0) * 0.1 || 1;
            y1 += Math.abs(y1) * 0.1 || 1;
        } else {
            const pad = (y1 - y0) * 0.05;
            y0 -= pad;
            y1 += pad;
        }
        const yScale = plot.height / (y1 - y0);
        const toPx = x => plot.left + (x - x0) * xScale;
        const toPy = y => plot.top + plot.height - (y - y0) * yScale;

        // grid and axes
        const fg = cssVar("--fg-dim");
        ctx.font = "11px system-ui, sans-serif";
        ctx.fillStyle = fg;
        ctx.strokeStyle = cssVar("--grid");
        ctx.lineWidth = 1;
        const xStep = niceStep(x1 - x0, plot.width / 90);
        ctx.textAlign = "center";
        ctx.textBaseline = "top";
        for (let x = Math.ceil(x0 / xStep) * xStep; x <= x1; x += xStep) {
            const px = Math.round(toPx(x)) + 0.5;
            ctx.beginPath();
            ctx.moveTo(px, plot.top);
            ctx.lineTo(px, plot.top + plot.height);
            ctx.stroke();
            ctx.fillText(this.formatX(x, xStep), px, plot.top + plot.height + 6);
        }
        const yStep = niceStep(y1 - y0, plot.height / 40);
        ctx.textAlign = "right";
        ctx.textBaseline = "middle";
        for (let y = Math.ceil(y0 / yStep) * yStep; y <= y1; y += yStep) {
            const py = Math.round(toPy(y)) + 0.5;
            ctx.beginPath();
            ctx.moveTo(plot.left, py);
            ctx.lineTo(plot.left + plot.width, py);
            ctx.stroke();
            ctx.fillText(formatTick(y, yStep), plot.left - 6, py);
        }

        ctx.save();
        ctx.beginPath();
        ctx.rect(plot.left, plot.top, plot.width, plot.height);
        ctx.clip();

        this.series.forEach((s, seriesIndex) => {
            const color = s.color ?? cssVar(SERIES_COLORS[seriesIndex % SERIES_COLORS.length]);
            ctx.strokeStyle = color;
            ctx.fillStyle = color;
            ctx.lineWidth = 1.5;
            const from = Math.max(0, lowerBound(s.x, x0) - 1);
            const to = Math.min(s.x.length, lowerBound(s.x, x1) + 1);
            const n = to - from;
            if (n <= 0) {
                return;
            }

            if (n > plot.width * 2) {
                // min and max of each pixel column
                ctx.lineWidth = 1;
                ctx.beginPath();
                let column = -1;
                let min = 0;
                let max = 0;
                const flush = () => {
                    if (column >= 0) {
                        const px = plot.left + column + 0.5;
                        ctx.moveTo(px, toPy(max));
                        ctx.lineTo(px, toPy(min) + 0.5);
                    }
                };
                for (let i = from; i < to; i++) {
                    const y = s.y[i];
                    if (!Number.isFinite(y)) {
                        continue;
                    }
                    const c = Math.floor((s.x[i] - x0) * xScale);
                    if (c !== column) {
                        flush();
                        column = c;
                        min = max = y;
                    } else {
                        if (y < min) min = y;
                        if (y > max) max = y;
                    }
                }
                flush();
                ctx.stroke();
                return;
            }

            ctx.beginPath();
            let started = false;
            let lastPy = 0;
            for (let i = from; i < to; i++) {
                const y = s.y[i];
                if (!Number.isFinite(y) || (s.gaps && s.gaps[i])) {
                    started = false;
                    if (!Number.isFinite(y)) {
                        continue;
                    }
                }
                const px = toPx(s.x[i]);
                const py = toPy(y);
                if (!started) {
                    ctx.moveTo(px, py);
                    started = true;
                } else if (s.step) {
                    ctx.lineTo(px, lastPy);
                    ctx.lineTo(px, py);
                } else {
                    ctx.lineTo(px, py);
                }
                lastPy = py;
            }
            if (s.step && started) {
                ctx.lineTo(plot.left + plot.width, lastPy);
            }
            ctx.stroke();

            if (n < plot.width / 6) {
                for (let i = from; i < to; i++) {
                    if (Number.isFinite(s.y[i])) {
                        ctx.fillRect(toPx(s.x[i]) - 2, toPy(s.y[i]) - 2, 4, 4);
                    }
                }
            }
        });
        ctx.restore();

        // the point nearest to the mouse
        if (this.mouse && this.mouse.x >= plot.left && this.mouse.x <= plot.left + plot.width) {
            const mx = this.pxToX(this.mouse.x);
            let best = null;
            this.series.forEach((s, seriesIndex) => {
                if (!s.x.length) {
                    return;
                }
                let i = lowerBound(s.x, mx);
                if (i > 0 && (i === s.x.length || mx - s.x[i - 1] < s.x[i] - mx)) {
                    i--;
                }
                const distance = Math.abs(toPx(s.x[i]) - this.mouse.x) + Math.abs(toPy(s.y[i]) - this.mouse.y) * 0.25;
                if (!best || distance < best.distance) {
                    best = { series: s, seriesIndex, index: i, distance };
                }
            });
            ctx.strokeStyle = cssVar("--fg-dim");
            ctx.setLineDash([3, 3]);
            ctx.beginPath();
            ctx.moveTo(Math.round(this.mouse.x) + 0.5, plot.top);
            ctx.lineTo(Math.round(this.mouse.x) + 0.5, plot.top + plot.height);
            ctx.stroke();
            ctx.setLineDash([]);
            if (best) {
                this.hover = best;
                const s = best.series;
                const px = toPx(s.x[best.index]);
                const py = toPy(s.y[best.index]);
                ctx.fillStyle = s.color ?? cssVar(SERIES_COLORS[best.seriesIndex % SERIES_COLORS.length]);
                ctx.beginPath();
                ctx.arc(px, py, 4, 0, Math.PI * 2);
                ctx.fill();
                const label = `${s.name}: ${this.formatY(s.y[best.index])}  @ ${this.formatX(s.x[best.index])}` + (s.label ? `  ${s.label(best.index)}` : "");
                ctx.font = "12px system-ui, sans-serif";
                const textWidth = ctx.measureText(label).width;
                let tx = px + 10;
                if (tx + textWidth + 10 > width) {
                    tx = px - textWidth - 18;
                }
                const ty = Math.max(plot.top, Math.min(py - 26, plot.top + plot.height - 22));
                ctx.fillStyle = cssVar("--tooltip-bg");
                ctx.fillRect(tx, ty, textWidth + 10, 20);
                ctx.fillStyle = cssVar("--fg");
                ctx.textAlign = "left";
                ctx.textBaseline = "middle";
                ctx.fillText(label, tx + 5, ty + 10);
            }
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

// Bar chart of the histogram: bins [{label, count}].
export function drawHistogram(canvas, bins) {
    const { ctx, width, height } = setupCanvas(canvas);
    if (!bins.length) {
        return;
    }
    const max = Math.max(1, ...bins.map(bin => bin.count));
    const bottom = 16;
    const barWidth = width / bins.length;
    ctx.font = "10px system-ui, sans-serif";
    ctx.textAlign = "center";
    ctx.textBaseline = "top";
    bins.forEach((bin, i) => {
        const h = bin.count ? Math.max(1, (Math.log1p(bin.count) / Math.log1p(max)) * (height - bottom - 12)) : 0;
        ctx.fillStyle = cssVar("--accent");
        ctx.fillRect(i * barWidth + 1, height - bottom - h, barWidth - 2, h);
        ctx.fillStyle = cssVar("--fg-dim");
        if (bin.count) {
            ctx.fillText(String(bin.count), i * barWidth + barWidth / 2, Math.max(0, height - bottom - h - 11));
        }
        ctx.fillText(bin.label, i * barWidth + barWidth / 2, height - bottom + 3);
    });
}
