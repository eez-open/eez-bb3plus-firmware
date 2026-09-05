// Debug log records (bb3/debug_log.h): loading, indexing and filtering.
//
// Records are the parsed JSON objects of the lines, with these properties
// added (all starting with _, they are not shown):
//   _i       index in model.records
//   _src     index in model.sources (the file)
//   _t       microseconds on the time axis of all the loaded files: "us" plus
//            an offset for each new session (us starts from 0 at each boot)
//   _meta    module records: ModuleMetadata of the module in the slot
//   _assetsData  module rx frames with the assets data (not fields)

import * as P from "./protocol.js";

export const SEVERITIES = ["debug", "info", "warning", "error"];
export const LEVEL_NAMES = ["off", "basic", "SCPI", "module", "module frames"];

export function getSeverity(r) {
    return r.sev ?? "debug";
}

const FILTER_KEYS = {
    sev: r => getSeverity(r),
    cat: r => r.cat ?? "-",
    slot: r => (r.slot === undefined ? "-" : String(r.slot)),
    type: r => r.type ?? "-",
    dir: r => r.dir ?? "-"
};

// Splits the text, which comes in chunks, into lines.
export class LineSplitter {
    constructor(onLine) {
        this.onLine = onLine;
        this.rest = "";
    }

    push(text) {
        let start = 0;
        let end;
        if (this.rest) {
            end = text.indexOf("\n");
            if (end === -1) {
                this.rest += text;
                return;
            }
            this.onLine(this.rest + text.slice(0, end));
            this.rest = "";
            start = end + 1;
        }
        while ((end = text.indexOf("\n", start)) !== -1) {
            this.onLine(text.slice(start, end));
            start = end + 1;
        }
        this.rest = text.slice(start);
    }

    // the last line, without the line terminator
    end() {
        if (this.rest) {
            this.onLine(this.rest);
            this.rest = "";
        }
    }
}

export class LogModel {
    constructor() {
        this.clear();
    }

    clear() {
        this.records = [];
        this.sources = [];
        this.modules = []; // ModuleMetadata in the order of the module boots
        this.counts = {};
        for (const key of Object.keys(FILTER_KEYS)) {
            this.counts[key] = new Map();
        }
        this.fieldNames = new Set();
        this.tMin = Infinity;
        this.tMax = -Infinity;
        this._metaBySlot = new Map();
        this._assets = new Map(); // slot -> "requested" | "receiving"
        this._tOffset = 0;
        this._lastT = -Infinity;
        this._lastUs = 0;
    }

    addSource(source) {
        source.index = this.sources.length;
        this.sources.push(source);
        return source;
    }

    addLine(line, source) {
        if (line.endsWith("\r")) {
            line = line.slice(0, -1);
        }
        if (!line) {
            return;
        }

        let r;
        try {
            r = JSON.parse(line);
            if (typeof r !== "object" || r === null || Array.isArray(r)) {
                throw new Error("not an object");
            }
        } catch {
            r = { time: "", us: this._lastUs, level: 0, cat: "invalid", sev: "error", msg: line.length > 1000 ? line.slice(0, 1000) + "…" : line };
        }

        // logs recorded before the module category was renamed
        if (r.cat === "dib") {
            r.cat = "module";
        }

        r._i = this.records.length;
        r._src = source.index;

        // a new session (us from 0 again) continues after the previous one
        const us = typeof r.us === "number" ? r.us : this._lastUs;
        if (us + this._tOffset < this._lastT - 1e6) {
            this._tOffset = this._lastT + 1e6 - us;
        }
        r._t = us + this._tOffset;
        this._lastUs = us;
        if (r._t > this._lastT) {
            this._lastT = r._t;
        }
        if (r._t < this.tMin) {
            this.tMin = r._t;
        }
        if (r._t > this.tMax) {
            this.tMax = r._t;
        }

        for (const [key, getKey] of Object.entries(FILTER_KEYS)) {
            const counts = this.counts[key];
            const value = getKey(r);
            counts.set(value, (counts.get(value) ?? 0) + 1);
        }

        if (r.cat === "module" && typeof r.slot === "number") {
            this.indexModuleRecord(r);
        }

        this.records.push(r);
    }

    indexModuleRecord(r) {
        const slot = r.slot;
        if (r.type === "boot") {
            const meta = new P.ModuleMetadata(slot, r);
            this._metaBySlot.set(slot, meta);
            this.modules.push(meta);
            this._assets.delete(slot);
        } else if (r.type === "metadata") {
            let meta = this._metaBySlot.get(slot);
            if (!meta) {
                meta = new P.ModuleMetadata(slot);
                this._metaBySlot.set(slot, meta);
                this.modules.push(meta);
            }
            meta.addLine(r.msg ?? "");
        } else if (r.type === "comm" && typeof r.msg === "string") {
            if (r.msg.startsWith("Assets requested")) {
                this._assets.set(slot, "requested");
            } else if (/assets/i.test(r.msg)) {
                // received or failed
                this._assets.delete(slot);
            }
        } else if (r.type === "frame" && r.dir === "rx" && typeof r.data === "string") {
            const state = this._assets.get(slot);
            if (state === "receiving") {
                r._assetsData = true;
            } else if (state === "requested" && P.parseFields(P.hexToBytes(r.data)).some(field => field.tag === P.TAG.ASSETS)) {
                // the following frames are the assets data
                this._assets.set(slot, "receiving");
            }
        } else if (r.type === "field" && r.name) {
            this.fieldNames.add(r.name);
            if (r.tag >= P.CUSTOM_FIELD_TAG_START) {
                this.learnCustomField(r);
            }
        }
        r._meta = this._metaBySlot.get(slot);
    }

    // Without the metadata (the level was set after the module boot) the
    // custom field names, and the type (from the length and the value), are
    // from the field records.
    learnCustomField(r) {
        let meta = this._metaBySlot.get(r.slot);
        if (!meta) {
            meta = new P.ModuleMetadata(r.slot);
            this._metaBySlot.set(r.slot, meta);
            this.modules.push(meta);
        }
        const index = r.tag - P.CUSTOM_FIELD_TAG_START;
        let field = meta.customFields[index];
        if (!field) {
            field = { index, name: r.name, tag: r.tag, valueType: undefined, size: r.len, unit: 255, learned: true };
            meta.customFields[index] = field;
        }
        if (field.learned && typeof r.value === "number") {
            const real = !Number.isInteger(r.value);
            if (r.len === 8) {
                if (real || field.valueType == null) {
                    field.valueType = real ? P.VALUE_TYPE.DOUBLE : P.VALUE_TYPE.INT64;
                }
            } else if (r.len === 4) {
                if (real) {
                    field.valueType = P.VALUE_TYPE.FLOAT;
                }
            } else if (r.len === 2 && field.valueType == null) {
                field.valueType = P.VALUE_TYPE.INT16;
            } else if (r.len === 1 && field.valueType == null) {
                field.valueType = P.VALUE_TYPE.UINT8;
            }
        }
    }

    getSourceName(r) {
        return this.sources[r._src]?.name ?? "";
    }
}

////////////////////////////////////////////////////////////////////////////////
// Module frames and fields of the records

const frameCache = new Map();
const FRAME_CACHE_SIZE = 5000;

// Decoded frame of the "frame" record (cached for the recently used).
export function getFrame(r) {
    let frame = frameCache.get(r);
    if (frame) {
        frameCache.delete(r);
        frameCache.set(r, frame);
        return frame;
    }
    frame = P.decodeFrame(P.hexToBytes(r.data ?? ""), r._meta, r._assetsData);
    frameCache.set(r, frame);
    if (frameCache.size > FRAME_CACHE_SIZE) {
        frameCache.delete(frameCache.keys().next().value);
    }
    return frame;
}

export function clearFrameCache() {
    frameCache.clear();
}

// Names of the fields in the "frame" record, without decoding the values.
export function getFrameFieldNames(r) {
    if (!r._fieldNames) {
        if (r._assetsData) {
            r._fieldNames = [];
        } else {
            const bytes = P.hexToBytes(r.data ?? "");
            r._fieldNames = P.parseFields(bytes).map(field => {
                const name = P.getFieldName(field.tag, r._meta);
                return P.hasChannelIndex(field.tag) && field.valueLength > 0 && !field.truncated
                    ? P.formatFieldName(name, bytes[field.valueOffset])
                    : name;
            });
        }
    }
    return r._fieldNames;
}

// Decoded value of the "field" record: from "data" (hex) or "value".
export function getFieldRecordValue(r) {
    if (r._value) {
        return r._value;
    }
    if (typeof r.data === "string") {
        const bytes = P.hexToBytes(r.data);
        r._value = P.decodeValue(r.tag, bytes, r._meta);
        if (r.len > bytes.length) {
            r._value = { ...r._value, text: `${r._value.text} (first ${bytes.length} of ${r.len} B)`, truncated: true };
        }
    } else if (r.value !== undefined) {
        const field = r.tag >= P.CUSTOM_FIELD_TAG_START ? r._meta?.getCustomField(r.tag) : undefined;
        const unit = field ? P.getUnitName(field.unit) : "";
        const text = typeof r.value === "number" ? P.formatNumber(r.value) : String(r.value);
        r._value = { text: unit ? `${text} ${unit}` : text, values: typeof r.value === "number" ? { value: r.value } : {} };
    } else {
        r._value = { text: "" };
    }
    return r._value;
}

////////////////////////////////////////////////////////////////////////////////
// Summary (the text in the list)

const MAX_SUMMARY_LENGTH = 400;

function computeSummary(r) {
    switch (r.cat) {
        case "scpi": {
            let text = `${r.src ?? ""}: ${r.cmd ?? ""}`;
            if (r.out !== undefined) {
                text += ` → ${r.out}`;
            }
            if (Array.isArray(r.errors) && r.errors.length) {
                text += `  ✗ ${r.errors.join(", ")}`;
            }
            return text;
        }
        case "module":
            switch (r.type) {
                case "frame":
                    if (r._assetsData) {
                        return `${r.len} B assets data`;
                    }
                    return `${r.len} B: ${getFrameFieldNames(r).join(", ")}`;
                case "field":
                    return `${P.formatFieldName(r.name ?? P.getTagName(r.tag), r.ch)} = ${getFieldRecordValue(r).text}`;
                case "scpi":
                    return `${r.cmd} → ${r.result}, ${formatDuration(r.durationUs)}, request ${r.requestLength} B, response ${r.responseLength} B`;
                case "boot":
                    return r.moduleName
                        ? `${r.msg}: ${r.moduleBrand ?? ""} ${r.moduleName} ${r.firmwareVersion ?? ""} (${r.bridge}, ${r.frameSize} B frames)`
                        : `${r.msg} (${r.bridge})`;
            }
            return r.msg ?? "";
        case "log":
            if (r.firmware) {
                return `${r.msg}, firmware ${r.firmware}, level ${r.debugLevel}, part ${r.part}`;
            }
            return r.msg ?? "";
    }
    return r.msg ?? "";
}

export function getSummary(r) {
    if (r._summary === undefined) {
        let text = computeSummary(r);
        if (text.length > MAX_SUMMARY_LENGTH) {
            text = text.slice(0, MAX_SUMMARY_LENGTH) + "…";
        }
        r._summary = text;
    }
    return r._summary;
}

export function formatDuration(us) {
    if (typeof us !== "number") {
        return "";
    }
    if (us < 1000) {
        return `${us} µs`;
    }
    if (us < 1e6) {
        return `${P.formatNumber(us / 1000, 4)} ms`;
    }
    return `${P.formatNumber(us / 1e6, 4)} s`;
}

export function toJson(r, indent) {
    return JSON.stringify(r, (key, value) => (key.startsWith("_") ? undefined : value), indent);
}

function getSearchText(r) {
    if (r._search === undefined) {
        r._search = `${getSummary(r)}\n${toJson(r)}`.toLowerCase();
    }
    return r._search;
}

////////////////////////////////////////////////////////////////////////////////
// Filter

export class Filter {
    constructor() {
        this.maxLevel = 4;
        // hidden values of FILTER_KEYS, so the new values are shown
        this.hidden = {};
        for (const key of Object.keys(FILTER_KEYS)) {
            this.hidden[key] = new Set();
        }
        this.text = "";
        this.regex = false;
        this.field = "";
        this.tRange = null; // [from, to] of _t
    }

    isHidden(key, value) {
        return this.hidden[key].has(value);
    }

    // Returns the predicate or throws (invalid regular expression).
    compile() {
        const maxLevel = this.maxLevel;
        const hidden = Object.entries(this.hidden).filter(([, values]) => values.size > 0).map(([key, values]) => [FILTER_KEYS[key], values]);
        const tRange = this.tRange;

        let textMatch = null;
        if (this.text) {
            if (this.regex) {
                const re = new RegExp(this.text, "i");
                textMatch = r => re.test(getSearchText(r));
            } else {
                const text = this.text.toLowerCase();
                textMatch = r => getSearchText(r).includes(text);
            }
        }

        // field name (part of it, case insensitive) or tag number
        let fieldMatch = null;
        const field = this.field.trim();
        if (field) {
            const tag = /^\d+$/.test(field) ? Number(field) : null;
            const name = field.toLowerCase();
            const nameMatches = fieldName => fieldName.toLowerCase().includes(name);
            fieldMatch = r => {
                if (r.cat !== "module") {
                    return false;
                }
                if (r.type === "field") {
                    return tag !== null ? r.tag === tag : nameMatches(r.name ?? "");
                }
                if (r.type === "frame") {
                    if (tag !== null) {
                        return !r._assetsData && P.parseFields(P.hexToBytes(r.data ?? "")).some(f => f.tag === tag);
                    }
                    return getFrameFieldNames(r).some(nameMatches);
                }
                return false;
            };
        }

        return r => {
            if ((r.level ?? 0) > maxLevel) {
                return false;
            }
            for (const [getKey, values] of hidden) {
                if (values.has(getKey(r))) {
                    return false;
                }
            }
            if (tRange && (r._t < tRange[0] || r._t > tRange[1])) {
                return false;
            }
            if (fieldMatch && !fieldMatch(r)) {
                return false;
            }
            if (textMatch && !textMatch(r)) {
                return false;
            }
            return true;
        };
    }
}

// Indexes of the records from "from" that match the predicate.
export function applyFilter(records, predicate, from = 0) {
    const result = [];
    for (let i = from; i < records.length; i++) {
        if (predicate(records[i])) {
            result.push(i);
        }
    }
    return result;
}

////////////////////////////////////////////////////////////////////////////////
// Loading

// Reads the stream of the log file (from the file input, drag and drop or the
// server) into the model.
export async function readStream(stream, model, source, onProgress) {
    const reader = stream.getReader();
    const decoder = new TextDecoder();
    const splitter = new LineSplitter(line => model.addLine(line, source));
    let loaded = 0;
    for (;;) {
        const { done, value } = await reader.read();
        if (done) {
            break;
        }
        loaded += value.length;
        splitter.push(decoder.decode(value, { stream: true }));
        onProgress?.(loaded);
    }
    splitter.push(decoder.decode());
    // From the server: a line not terminated yet (the file is being written)
    // is read again with the next part of the file.
    const rest = splitter.rest;
    splitter.rest = "";
    if (!source.server) {
        if (rest) {
            model.addLine(rest, source);
        }
        return loaded;
    }
    return loaded - new TextEncoder().encode(rest).length;
}
