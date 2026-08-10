// Analysis of the DIB module communication: frame statistics, field values in
// time, sample streams (FIELD_SAMPLES) and the SCPI commands forwarded to the
// modules. From the frames (debug level 4) or, for the slots and directions
// without frames, from the field records (level 3).

import * as P from "./protocol.js";
import { getFieldRecordValue, formatDuration } from "./model.js";
import { el, Chart, drawHistogram } from "./widgets.js";

// samples stored per stream for the chart, the statistics count all of them
const MAX_STREAM_SAMPLES = 5000000;

const DT_BINS = [
    [100, "<0.1"], [200, "0.2"], [500, "0.5"], [1000, "1"], [2000, "2"], [5000, "5"], [10000, "10"],
    [20000, "20"], [50000, "50"], [100000, "100"], [200000, "200"], [500000, "500"], [1000000, "1000"], [Infinity, ">1000"]
];

////////////////////////////////////////////////////////////////////////////////

// Analyzes the records in the time range (all if null). Long logs are
// analyzed in parts, onProgress(fraction) between them.
export async function analyze(model, tRange, onProgress) {
    const records = model.records;
    const inRange = r => !tRange || (r._t >= tRange[0] && r._t <= tRange[1]);

    // At level 4 the fields are in the frames (and in the field records), at
    // level 3 only in the field records: the level is from the "log" records.
    // Before the first of them (not in the log), the field records are used
    // for the slots and directions without the frames.
    const withFrames = new Set();
    for (const r of records) {
        if (r.cat === "dib" && r.type === "frame" && inRange(r)) {
            withFrames.add(`${r.slot}|${r.dir}`);
        }
    }
    let level = null;

    const result = {
        frameStats: new Map(),
        series: new Map(),
        streams: new Map(),
        scpi: [],
        tMin: model.tMin
    };
    const scpiState = new Map();

    const CHUNK = 20000;
    for (let start = 0; start < records.length; start += CHUNK) {
        const end = Math.min(records.length, start + CHUNK);
        for (let i = start; i < end; i++) {
            const r = records[i];
            if (r.cat === "log") {
                level = getLogLevel(r) ?? level;
                continue;
            }
            if (r.cat !== "dib" || !inRange(r)) {
                continue;
            }
            if (r.type === "frame") {
                analyzeFrame(result, scpiState, r);
            } else if (r.type === "field" && (level !== null ? level < 4 : !withFrames.has(`${r.slot}|${r.dir}`))) {
                analyzeFieldRecord(result, scpiState, r);
            }
        }
        if (end < records.length) {
            onProgress?.(end / records.length);
            await new Promise(resolve => setTimeout(resolve, 0));
        }
    }

    for (const stats of result.frameStats.values()) {
        finishFrameStats(stats);
    }

    return result;
}

// debug log level from the "log" record (the file header or the level change)
function getLogLevel(r) {
    if (typeof r.debugLevel === "number") {
        return r.debugLevel;
    }
    const m = typeof r.msg === "string" ? /level changed from \d+ to (\d+)/.exec(r.msg) : null;
    return m ? Number(m[1]) : null;
}

function getFrameStats(result, r) {
    const key = `${r.slot}|${r.dir}`;
    let stats = result.frameStats.get(key);
    if (!stats) {
        stats = {
            slot: r.slot,
            dir: r.dir,
            moduleName: r._meta?.moduleName ?? "",
            frames: 0,
            bytes: 0,
            maxLength: 0,
            t0: r._t,
            t1: r._t,
            lastT: null,
            dts: [],
            fields: new Map(),
            assetsFrames: 0
        };
        result.frameStats.set(key, stats);
    }
    return stats;
}

function analyzeFrame(result, scpiState, r) {
    const stats = getFrameStats(result, r);
    if (r._meta?.moduleName) {
        // the first frames (assets) are before the module boot
        stats.moduleName = r._meta.moduleName;
    }
    stats.frames++;
    stats.bytes += r.len ?? 0;
    stats.maxLength = Math.max(stats.maxLength, r.len ?? 0);
    stats.t1 = r._t;
    if (stats.lastT !== null) {
        stats.dts.push(r._t - stats.lastT);
    }
    stats.lastT = r._t;

    if (r._assetsData) {
        stats.assetsFrames++;
        return;
    }

    const frame = P.decodeFrame(P.hexToBytes(r.data ?? ""), r._meta, false);
    for (const field of frame.fields) {
        const name = P.formatFieldName(field.name, field.ch);
        let fieldStats = stats.fields.get(name);
        if (!fieldStats) {
            fieldStats = { name, tag: field.tag, count: 0, bytes: 0 };
            stats.fields.set(name, fieldStats);
        }
        fieldStats.count++;
        fieldStats.bytes += field.length;

        if (field.truncated) {
            continue;
        }
        if (field.tag === P.TAG.FIELD_SAMPLES) {
            if (field.decoded.samples) {
                addSamples(result, r, field.decoded.samples);
            }
            continue;
        }
        addSeriesPoint(result, r, field.tag, field.ch, field.name, field.decoded);
        if (field.decoded.chunk) {
            addScpiChunk(result, scpiState, r, field.tag, field.decoded.chunk, false);
        }
    }
}

function analyzeFieldRecord(result, scpiState, r) {
    const decoded = getFieldRecordValue(r);
    addSeriesPoint(result, r, r.tag, r.ch, r.name ?? P.getTagName(r.tag), decoded);
    if (decoded.chunk) {
        addScpiChunk(result, scpiState, r, r.tag, decoded.chunk, !!decoded.truncated);
    }
}

function finishFrameStats(stats) {
    const dts = Float64Array.from(stats.dts).sort();
    stats.dtSorted = dts;
    const percentile = p => (dts.length ? dts[Math.min(dts.length - 1, Math.floor(p * dts.length))] : NaN);
    stats.dtMin = dts.length ? dts[0] : NaN;
    stats.dtMax = dts.length ? dts[dts.length - 1] : NaN;
    stats.dtP50 = percentile(0.5);
    stats.dtP95 = percentile(0.95);
    stats.dtP99 = percentile(0.99);
    stats.dtAvg = dts.length ? dts.reduce((a, b) => a + b, 0) / dts.length : NaN;
    stats.histogram = DT_BINS.map(([, label]) => ({ label, count: 0 }));
    for (const dt of dts) {
        const bin = DT_BINS.findIndex(([limit]) => dt < limit);
        stats.histogram[bin].count++;
    }
    const duration = (stats.t1 - stats.t0) / 1e6;
    stats.rate = duration > 0 ? (stats.frames - 1) / duration : NaN;
    stats.dts = null;
}

////////////////////////////////////////////////////////////////////////////////
// Field series

function addSeriesPoint(result, r, tag, ch, name, decoded) {
    const key = `${r.slot}|${r.dir}|${P.getFieldKey(tag, ch)}`;
    let series = result.series.get(key);
    if (!series) {
        series = {
            key,
            slot: r.slot,
            dir: r.dir,
            tag,
            ch,
            name: P.formatFieldName(name, ch),
            t: [],
            records: [],
            values: [],
            texts: [],
            numericKeys: new Set()
        };
        result.series.set(key, series);
    }
    series.t.push(r._t);
    series.records.push(r._i);
    series.values.push(decoded.values ?? null);
    series.texts.push(decoded.text);
    if (decoded.values) {
        for (const [valueKey, value] of Object.entries(decoded.values)) {
            if (typeof value === "number") {
                series.numericKeys.add(valueKey);
            }
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Sample streams

function addSamples(result, r, samples) {
    const key = `${r.slot}|${samples.fieldIndex}|${samples.generation}`;
    let stream = result.streams.get(key);
    if (!stream) {
        stream = {
            key,
            slot: r.slot,
            fieldIndex: samples.fieldIndex,
            name: samples.fieldName,
            generation: samples.generation,
            format: samples.format,
            period: samples.period,
            chunks: 0,
            samples: 0,
            firstSeq: samples.seq,
            nextSeq: undefined,
            lost: 0,
            gaps: [],
            backwards: 0,
            truncated: 0,
            t0: r._t,
            t1: r._t,
            x: [],
            y: [],
            gapMarks: [],
            chunkRecords: [],
            chunkFirstPoint: [],
            stored: true
        };
        result.streams.set(key, stream);
    }

    stream.chunks++;
    stream.samples += samples.count;
    stream.t1 = r._t;
    if (samples.truncated) {
        stream.truncated++;
    }

    let gap = false;
    if (stream.nextSeq !== undefined && samples.seq !== stream.nextSeq) {
        if (samples.seq > stream.nextSeq) {
            const missing = samples.seq - stream.nextSeq;
            stream.lost += missing;
            stream.gaps.push({ seq: stream.nextSeq, missing, record: r._i, t: r._t });
        } else {
            stream.backwards++;
            stream.gaps.push({ seq: samples.seq, missing: samples.seq - stream.nextSeq, record: r._i, t: r._t });
        }
        gap = true;
    }
    stream.nextSeq = samples.seq + samples.count;

    if (stream.stored && stream.x.length + samples.values.length > MAX_STREAM_SAMPLES) {
        stream.stored = false;
    }
    if (stream.stored) {
        stream.chunkRecords.push(r._i);
        stream.chunkFirstPoint.push(stream.x.length);
        const period = samples.period;
        for (let j = 0; j < samples.values.length; j++) {
            stream.x.push((samples.seq + j) * period);
            stream.y.push(samples.values[j]);
            stream.gapMarks.push(gap && j === 0 ? 1 : 0);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// SCPI forwarded to the modules: the chunks of the request (tx) and the
// response (rx) assembled by the request id

function addScpiChunk(result, scpiState, r, tag, chunk, truncated) {
    let state = scpiState.get(r.slot);
    if (!state) {
        state = { request: null, pending: new Map() };
        scpiState.set(r.slot, state);
    }

    if (tag === P.TAG.SCPI_REQUEST) {
        if (chunk.first) {
            state.request = { id: chunk.id, data: new Uint8Array(chunk.total), received: 0, t: r._t, record: r._i, truncated };
        }
        const request = state.request;
        if (!request || request.id !== chunk.id) {
            return;
        }
        request.data.set(chunk.data.subarray(0, Math.max(0, request.data.length - chunk.offset)), chunk.offset);
        request.received += chunk.data.length;
        request.truncated ||= truncated;
        if (chunk.last) {
            const decoded = request.truncated || request.received < request.data.length
                ? { text: "(incomplete in the log)", props: [] }
                : P.decodeScpiRequest(request.data, r._meta);
            const transaction = {
                slot: r.slot,
                id: chunk.id,
                t: request.t,
                record: request.record,
                requestLength: request.data.length,
                request: decoded,
                command: decoded.command,
                response: null
            };
            result.scpi.push(transaction);
            state.pending.set(chunk.id, transaction);
            state.request = null;
        }
    } else {
        const transaction = state.pending.get(chunk.id);
        if (!transaction) {
            return;
        }
        if (chunk.first) {
            transaction.responseData = new Uint8Array(chunk.total);
            transaction.responseReceived = 0;
            transaction.responseTruncated = false;
        }
        if (!transaction.responseData) {
            return;
        }
        transaction.responseData.set(chunk.data.subarray(0, Math.max(0, transaction.responseData.length - chunk.offset)), chunk.offset);
        transaction.responseReceived += chunk.data.length;
        transaction.responseTruncated ||= truncated;
        if (chunk.last) {
            transaction.responseLength = transaction.responseData.length;
            transaction.response = transaction.responseTruncated || transaction.responseReceived < transaction.responseData.length
                ? { text: "(incomplete in the log)", errors: [], items: [] }
                : P.decodeScpiResponse(transaction.responseData, r._meta, transaction.command);
            transaction.responseRecord = r._i;
            transaction.latencyUs = r._t - transaction.t;
            transaction.responseData = null;
            state.pending.delete(chunk.id);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Views

function table(columns, rows, { onRowClick, rowClass } = {}) {
    return el("table", { class: "data" },
        el("thead", {}, el("tr", {}, columns.map(column => el("th", { class: column.num ? "num" : "" }, column.title)))),
        el("tbody", {}, rows.map((row, i) => el("tr", {
            class: [onRowClick ? "clickable" : "", rowClass?.(row) ?? ""].join(" ").trim() || undefined,
            onclick: onRowClick ? () => onRowClick(row, i) : undefined
        }, columns.map(column => el("td", { class: column.num ? "num" : "" }, column.value(row))))))
    );
}

function fmt(value, digits = 4) {
    return Number.isFinite(value) ? P.formatNumber(value, digits) : "";
}

function fmtMs(us) {
    return Number.isFinite(us) ? P.formatNumber(us / 1000, 4) : "";
}

// x axis of the charts: seconds since the start of the log
function makeTimeFormat(tMin) {
    return {
        toX: t => (t - tMin) / 1e6,
        formatX: (x, step) => `${x.toFixed(step !== undefined && step < 1 ? Math.min(6, Math.ceil(-Math.log10(step))) : 3)} s`
    };
}

// Modules (metadata)

export function renderModules(container, model, selected, ctx) {
    container.replaceChildren();
    if (!model.modules.length) {
        container.append(el("div", { class: "empty" }, "No DIB module boot or metadata records (debug level 1 shows the module boot, level 3 the metadata)."));
        return;
    }
    const meta = selected && model.modules.includes(selected) ? selected : model.modules[0];

    const list = el("div", { class: "module-list" }, model.modules.map(m => el("button", {
        class: m === meta ? "active" : "",
        onclick: () => ctx.showModule(m)
    }, `Slot ${m.slot}: ${m.moduleName || "?"}${m.bootRecord?.time ? ` (${m.bootRecord.time.slice(11)})` : ""}`)));

    const content = el("div", { class: "module-content" });
    content.append(el("h3", {}, `Slot ${meta.slot}: ${meta.moduleBrand} ${meta.moduleName} ${meta.firmwareVersion}`));
    if (meta.bootRecord) {
        const boot = meta.bootRecord;
        content.append(el("div", { class: "note" },
            `${boot.msg}, bridge ${boot.bridge}, frame size ${boot.frameSize} B${boot.variableFrameSize ? " (variable)" : ""}, `,
            el("button", { class: "link", onclick: () => ctx.selectRecord(boot._i) }, "boot record")));
    }
    if (!meta.lines.length) {
        content.append(el("div", { class: "note" }, "No metadata in the log (debug level 3 logs it at the module boot), the custom field names are from the field records."));
    }

    if (meta.channels.length) {
        content.append(el("h4", {}, `Channels (${meta.channels.length})`));
        content.append(table([
            { title: "#", value: c => `@n${c.index + 1}` },
            { title: "type", value: c => c.type },
            { title: "properties", value: c => c.properties.map(([name, value]) => `${name}: ${value}`).join(", ") }
        ], meta.channels));
    }

    const customFields = meta.customFields.filter(f => f);
    if (customFields.length) {
        content.append(el("h4", {}, `Custom fields (${customFields.length})`));
        content.append(table([
            { title: "index", num: true, value: f => f.index },
            { title: "tag", num: true, value: f => f.tag },
            { title: "name", value: f => f.name },
            { title: "type", value: f => P.getValueTypeName(f.valueType) },
            { title: "direction", value: f => f.direction },
            { title: "flags", value: f => [f.flags & 1 ? "PERSISTENT" : "", f.flags & 2 ? "SAMPLED" : ""].filter(s => s).join(" ") },
            { title: "offset", num: true, value: f => f.offset },
            { title: "size", num: true, value: f => f.size },
            { title: "unit", value: f => P.getUnitName(f.unit) },
            { title: "max SPS", num: true, value: f => (f.maxSampleRate ? f.maxSampleRate : "") }
        ], customFields));
    }

    const commands = meta.scpiCommands.filter(c => c);
    if (commands.length) {
        content.append(el("h4", {}, `SCPI commands (${commands.length}), max message ${meta.scpiMaxMessageSize} B`));
        content.append(table([
            { title: "id", num: true, value: c => c.id },
            { title: "pattern", value: c => el("code", {}, c.pattern) },
            { title: "flags", value: c => [c.flags & 1 ? "QUERY" : "", c.flags & 2 ? "APPLY_ON_DIB_SYNC" : ""].filter(s => s).join(" ") },
            { title: "timeout", num: true, value: c => `${c.timeoutMs} ms` },
            { title: "addressing", value: c => `${c.addressing}${c.addressing === "BB3" || c.addressing === "SELECTED" || c.addressing === "MODULE" ? "" : ` ${c.addressingIndex}`}` },
            { title: "params", num: true, value: c => c.params.length },
            { title: "response", num: true, value: c => c.response.length }
        ], commands));
    }

    const enums = meta.scpiEnums.map((members, index) => ({ index, members })).filter(e => e.members);
    if (enums.length) {
        content.append(el("h4", {}, `SCPI enums (${enums.length})`));
        content.append(table([
            { title: "index", num: true, value: e => e.index },
            { title: "members", value: e => e.members.map(m => `${m.name}=${m.value}`).join(", ") }
        ], enums));
    }

    if (meta.lines.length) {
        content.append(el("details", { class: "raw" }, el("summary", {}, "Metadata text"), el("pre", {}, meta.lines.join("\n"))));
    }

    container.append(el("div", { class: "modules" }, list, content));
}

// Frames

export function renderFrames(container, analysis, ctx) {
    container.replaceChildren();
    const stats = [...analysis.frameStats.values()].sort((a, b) => a.slot - b.slot || a.dir.localeCompare(b.dir));
    if (!stats.length) {
        container.append(el("div", { class: "empty" }, "No DIB frames (debug level 4 logs the frames)."));
        return;
    }

    container.append(el("div", { class: "note" }, "Frames that are not empty, Δt is the time between the consecutive frames of the same slot and direction (ms)."));
    container.append(table([
        { title: "slot", value: s => `${s.slot} ${s.moduleName}` },
        { title: "dir", value: s => s.dir },
        { title: "frames", num: true, value: s => s.frames },
        { title: "frames/s", num: true, value: s => fmt(s.rate) },
        { title: "bytes", num: true, value: s => s.bytes },
        { title: "avg len", num: true, value: s => fmt(s.bytes / s.frames) },
        { title: "max len", num: true, value: s => s.maxLength },
        { title: "Δt min", num: true, value: s => fmtMs(s.dtMin) },
        { title: "Δt avg", num: true, value: s => fmtMs(s.dtAvg) },
        { title: "Δt p50", num: true, value: s => fmtMs(s.dtP50) },
        { title: "Δt p95", num: true, value: s => fmtMs(s.dtP95) },
        { title: "Δt p99", num: true, value: s => fmtMs(s.dtP99) },
        { title: "Δt max", num: true, value: s => fmtMs(s.dtMax) },
        { title: "assets", num: true, value: s => s.assetsFrames || "" }
    ], stats));

    for (const s of stats) {
        const canvas = el("canvas", { class: "histogram" });
        const fields = [...s.fields.values()].sort((a, b) => b.count - a.count);
        container.append(el("div", { class: "frame-stats" },
            el("h4", {}, `Slot ${s.slot} ${s.moduleName} ${s.dir}: ${s.frames} frames`),
            el("div", { class: "frame-stats-row" },
                el("div", { class: "histogram-box" }, el("div", { class: "note" }, "Δt (ms) between the frames"), canvas),
                el("div", { class: "frame-fields" }, table([
                    { title: "field", value: f => f.name },
                    { title: "tag", num: true, value: f => f.tag },
                    { title: "count", num: true, value: f => f.count },
                    { title: "in frames", num: true, value: f => `${fmt((100 * f.count) / Math.max(1, s.frames - s.assetsFrames), 3)} %` },
                    { title: "bytes", num: true, value: f => f.bytes },
                    { title: "% of bytes", num: true, value: f => `${fmt((100 * f.bytes) / Math.max(1, s.bytes), 3)} %` }
                ], fields, { onRowClick: f => ctx.filterField(f.name) }))
            )
        ));
        requestAnimationFrame(() => drawHistogram(canvas, s.histogram));
    }
}

// Fields

export function renderFields(container, analysis, ctx, state) {
    container.replaceChildren();
    const allSeries = [...analysis.series.values()].sort((a, b) =>
        a.slot - b.slot || a.dir.localeCompare(b.dir) || a.tag - b.tag || (a.ch ?? -1) - (b.ch ?? -1));
    if (!allSeries.length) {
        container.append(el("div", { class: "empty" }, "No DIB fields (debug level 3 logs the fields, level 4 the frames)."));
        return;
    }

    const search = el("input", { type: "search", placeholder: "Filter fields", value: state.search ?? "" });
    const listBody = el("div", { class: "series-list" });
    const detail = el("div", { class: "series-detail" });

    // only the selection and the detail change, the list keeps its scroll
    // position
    const select = series => {
        state.seriesKey = series.key;
        state.valueKey = null;
        for (const item of listBody.children) {
            item.classList.toggle("active", item._series === series);
        }
        keepScrollPosition(container, () => renderSeriesDetail(detail, analysis, ctx, state));
    };

    const renderList = () => {
        const text = search.value.toLowerCase();
        state.search = search.value;
        listBody.replaceChildren(...allSeries
            .filter(s => !text || s.name.toLowerCase().includes(text) || String(s.tag) === text)
            .map(s => {
                const item = el("div", { class: `series-item${s.key === state.seriesKey ? " active" : ""}`, onclick: () => select(s) },
                    el("span", { class: "series-slot" }, `${s.slot} ${s.dir}`),
                    el("span", { class: "series-name" }, s.name),
                    el("span", { class: "series-count" }, s.t.length),
                    el("span", { class: "series-last" }, s.texts[s.texts.length - 1]));
                item._series = s;
                return item;
            }));
    };
    search.addEventListener("input", renderList);
    renderList();
    renderSeriesDetail(detail, analysis, ctx, state);

    container.append(el("div", { class: "fields-view" }, el("div", { class: "series-panel" }, search, listBody), detail));
}

// Runs render, which replaces the content of the scrolled container, and
// restores the scroll position.
function keepScrollPosition(scroller, render) {
    const scrollTop = scroller.scrollTop;
    render();
    scroller.scrollTop = scrollTop;
}

function renderSeriesDetail(right, analysis, ctx, state) {
    right.replaceChildren();
    const selected = state.seriesKey ? analysis.series.get(state.seriesKey) : null;
    if (!selected) {
        right.append(el("div", { class: "empty" }, "Select a field."));
    } else {
        const numericKeys = [...selected.numericKeys];
        const valueKey = state.valueKey && numericKeys.includes(state.valueKey) ? state.valueKey : numericKeys[0];
        const header = el("div", { class: "section-title" },
            `Slot ${selected.slot} ${selected.dir} ${selected.name} (tag ${selected.tag}): ${selected.t.length} values`);
        if (numericKeys.length > 1) {
            header.append(el("select", {
                onchange: event => {
                    state.valueKey = event.target.value;
                    renderSeriesDetail(right, analysis, ctx, state);
                }
            }, numericKeys.map(key => el("option", { value: key, selected: key === valueKey }, key))));
        }
        right.append(header);

        if (valueKey) {
            const { toX, formatX } = makeTimeFormat(analysis.tMin);
            const x = [];
            const y = [];
            const refs = [];
            selected.values.forEach((values, i) => {
                const value = values?.[valueKey];
                if (typeof value === "number") {
                    x.push(toX(selected.t[i]));
                    y.push(value);
                    refs.push(selected.records[i]);
                }
            });
            const integer = y.every(v => Number.isInteger(v));
            const canvas = el("canvas", { class: "chart" });
            right.append(canvas, el("div", { class: "note" }, "Wheel: zoom, drag: pan, double click: all, click: go to the record."));
            const chart = new Chart(canvas, {
                formatX,
                onClick: (series, index) => ctx.selectRecord(refs[index], true)
            });
            requestAnimationFrame(() => chart.setSeries([{ name: valueKey, x, y, step: integer, label: i => ctx.model.records[refs[i]]?.time?.slice(11) ?? "" }]));
        } else {
            right.append(el("div", { class: "note" }, "No numeric values."));
        }

        // changes of the value (the last ones)
        const changes = [];
        for (let i = 0; i < selected.texts.length && changes.length < 100000; i++) {
            if (i === 0 || selected.texts[i] !== selected.texts[i - 1]) {
                changes.push(i);
            }
        }
        const shown = changes.slice(-500).reverse();
        right.append(el("h4", {}, `Value changes: ${changes.length}${changes.length > shown.length ? `, the last ${shown.length}` : ""}`));
        right.append(table([
            { title: "time", value: i => ctx.model.records[selected.records[i]].time },
            { title: "value", value: i => selected.texts[i] }
        ], shown, { onRowClick: i => ctx.selectRecord(selected.records[i], true) }));
    }
}

// Sample streams

export function renderStreams(container, analysis, ctx, state) {
    container.replaceChildren();
    const streams = [...analysis.streams.values()].sort((a, b) => a.slot - b.slot || a.fieldIndex - b.fieldIndex || a.generation - b.generation);
    if (!streams.length) {
        container.append(el("div", { class: "empty" }, "No FIELD_SAMPLES (debug level 4 logs the frames with the samples)."));
        return;
    }

    container.append(el("div", { class: "note" }, "Streams of the sampled fields (FIELD_SAMPLES), a stream is a field and the generation of its FIELD_STREAM. Lost: samples missing in the sequence numbers."));
    const detail = el("div");
    const streamsTable = table([
        { title: "slot", num: true, value: s => s.slot },
        { title: "field", value: s => `${s.name} (${s.fieldIndex})` },
        { title: "gen", num: true, value: s => s.generation },
        { title: "format", value: s => ["FLOAT", "INT16", "INT24", "UINT8"][s.format] ?? s.format },
        { title: "period", value: s => (s.period < 1 ? `${fmt(s.period * 1e3)} ms` : `${fmt(s.period)} s`) },
        { title: "SPS", num: true, value: s => fmt(1 / s.period, 6) },
        { title: "chunks", num: true, value: s => s.chunks },
        { title: "samples", num: true, value: s => s.samples },
        { title: "seq", value: s => `${s.firstSeq} .. ${s.nextSeq - 1}` },
        { title: "lost", num: true, value: s => s.lost || "" },
        { title: "gaps", num: true, value: s => s.gaps.length || "" },
        { title: "samples/s in log", num: true, value: s => (s.t1 > s.t0 ? fmt(s.samples / ((s.t1 - s.t0) / 1e6), 5) : "") }
    ], streams, {
        // only the selection and the detail change, the table keeps its
        // scroll position
        onRowClick: (s, index) => {
            state.streamKey = s.key;
            [...streamsTable.tBodies[0].rows].forEach((row, i) => row.classList.toggle("active", i === index));
            keepScrollPosition(container, () => renderStreamDetail(detail, analysis, ctx, state));
        },
        rowClass: s => [s.key === state.streamKey ? "active" : "", s.lost || s.backwards ? "sev-warning" : ""].join(" ")
    });
    container.append(streamsTable, detail);
    renderStreamDetail(detail, analysis, ctx, state);
}

function renderStreamDetail(container, analysis, ctx, state) {
    container.replaceChildren();
    const selected = state.streamKey ? analysis.streams.get(state.streamKey) : null;
    if (!selected) {
        return;
    }

    container.append(el("h4", {}, `Slot ${selected.slot} ${selected.name}, generation ${selected.generation}: ${selected.samples} samples` +
        (selected.stored ? "" : ` (only the first ${selected.x.length} in the chart)`)));
    const canvas = el("canvas", { class: "chart" });
    container.append(canvas, el("div", { class: "note" }, "x: seq × period (s). Wheel: zoom, drag: pan, double click: all, click: go to the frame."));
    const chunkOfPoint = index => {
        let lo = 0;
        let hi = selected.chunkFirstPoint.length - 1;
        while (lo < hi) {
            const mid = (lo + hi + 1) >> 1;
            if (selected.chunkFirstPoint[mid] <= index) {
                lo = mid;
            } else {
                hi = mid - 1;
            }
        }
        return lo;
    };
    const chart = new Chart(canvas, {
        formatX: (x, step) => `${x.toFixed(step !== undefined && step < 1 ? Math.min(6, Math.ceil(-Math.log10(step))) : 3)} s`,
        onClick: (series, index) => ctx.selectRecord(selected.chunkRecords[chunkOfPoint(index)], true)
    });
    requestAnimationFrame(() => chart.setSeries([{
        name: selected.name,
        x: selected.x,
        y: selected.y,
        gaps: selected.gapMarks,
        step: selected.format === P.SAMPLE_FORMAT.UINT8,
        label: index => `seq ${Math.round(selected.x[index] / selected.period)}`
    }]));

    if (selected.gaps.length) {
        container.append(el("h4", {}, `Gaps: ${selected.gaps.length}`));
        container.append(table([
            { title: "time", value: g => ctx.model.records[g.record].time },
            { title: "expected seq", num: true, value: g => g.seq },
            { title: "missing", num: true, value: g => (g.missing > 0 ? g.missing : `${g.missing} (back)`) }
        ], selected.gaps.slice(0, 2000), { onRowClick: g => ctx.selectRecord(g.record, true) }));
    }
}

// SCPI over DIB

export function renderScpi(container, analysis, ctx) {
    container.replaceChildren();
    if (!analysis.scpi.length) {
        container.append(el("div", { class: "empty" }, "No SCPI_REQUEST fields (debug level 3 logs the fields, level 4 the frames)."));
        return;
    }
    const latencies = analysis.scpi.filter(t => t.response).map(t => t.latencyUs).sort((a, b) => a - b);
    container.append(el("div", { class: "note" },
        `${analysis.scpi.length} commands forwarded to the modules, ${latencies.length} with the response` +
        (latencies.length ? `, latency min ${formatDuration(latencies[0])}, median ${formatDuration(latencies[latencies.length >> 1])}, max ${formatDuration(latencies[latencies.length - 1])}` : "")));
    container.append(table([
        { title: "time", value: t => ctx.model.records[t.record].time?.slice(11) },
        { title: "slot", num: true, value: t => t.slot },
        { title: "id", num: true, value: t => t.id },
        { title: "request", value: t => el("code", {}, t.request.text) },
        { title: "B", num: true, value: t => t.requestLength },
        { title: "response", value: t => (t.response ? t.response.text : "(no response)") },
        { title: "errors", value: t => (t.response?.errors?.length ? t.response.errors.map(code => `${code} ${ctx.scpiErrors[code] ?? ""}`).join(", ") : "") },
        { title: "latency", num: true, value: t => (t.response ? formatDuration(t.latencyUs) : "") }
    ], analysis.scpi.slice(-5000).reverse(), {
        onRowClick: t => ctx.selectRecord(t.record, true),
        rowClass: t => (!t.response || t.response.errors?.length ? "sev-warning" : "")
    }));
}
