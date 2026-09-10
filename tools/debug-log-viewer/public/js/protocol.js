// Module communication protocol (eez-bb3plus-module-interface/bb3-module.h):
// frames, fields and their values, and the module metadata as it is in the
// debug log ("metadata" records).

export const FIELD_HEADER_SIZE = 6; // u16 tag, u32 length
export const MODULE_FIELD_TAG_START = 50000;

export const TAG = {
    NONE: 0,
    ASSETS: 1,
    SYNC: 2,
    SYNC_ACK: 3,
    SCPI_REQUEST: 4,
    SCPI_RESPONSE: 5,
    TRIGGER_STATE: 6,
    TRIGGER_MODULE_FLAGS: 7,
    DATETIME: 8,
    TRIGGER_EXECUTION: 9,
    TRIGGER_FINISHED: 10,
    TRIGGER_ERROR: 11,
    RESET: 12,
    SYNC_REQUEST: 13,
    INHIBIT: 14,
    ALL_OUTPUTS_OFF: 15,
    FIELD_STREAM: 16,
    FIELD_SAMPLES: 17,
    FIELD_SYNC: 18,
    POWER_STATE: 1011,
    POWER_CHANNEL_INDEX: 1012,
    POWER_LIST_REQUEST: 1013,
    POWER_LIST_POINTS: 1014,
    POWER_EVENT: 1015,
    CHANNEL_VALUE: 1016,
    DIAG_ADC_SPS_RATE: 10000,
    DIAG_SPI_TRANSFER_RATE: 10001
};

const TAG_NAMES = {};
for (const [name, tag] of Object.entries(TAG)) {
    TAG_NAMES[tag] = name;
}

export function getTagName(tag) {
    return TAG_NAMES[tag] ?? (tag >= MODULE_FIELD_TAG_START ? "MODULE_FIELD" : "UNKNOWN");
}

// fields with the channel index (u8) before the value
export function hasChannelIndex(tag) {
    return tag >= TAG.POWER_STATE && tag <= TAG.CHANNEL_VALUE;
}

const TRIGGER_STATES = ["IDLE", "INITIATED", "TRIGGERED", "EXECUTING"];
const POWER_EVENTS = { 1: "OVP_TRIPPED", 2: "OCP_TRIPPED", 3: "OPP_TRIPPED", 4: "REMOTE_SENSE_REVERSE_POLARITY" };
const POWER_STATE_FLAGS = [
    "OUTPUT_ENABLED", "CV", "CC", "OVP_TRIPPED", "OCP_TRIPPED", "OPP_TRIPPED", "CURRENT_RANGE_LOW", "RPOL",
    "POWER_OK", "TEST_OK", "CALIBRATING", "U_CAL_EXISTS", "I_CAL_EXISTS", "I_LOW_CAL_EXISTS", "INHIBITED",
    "TEMPERATURE_VALID"
];
const BB3_UNITS = ["", "V", "A"];

export const SAMPLE_FORMAT = { FLOAT: 0, INT16: 1, INT24: 2, UINT8: 3 };
const SAMPLE_FORMAT_NAMES = ["FLOAT", "INT16", "INT24", "UINT8"];
const SAMPLE_SIZES = [4, 2, 3, 1];

const SCPI_CHUNK_FIRST = 1;
const SCPI_CHUNK_LAST = 2;
const SCPI_NO_CHANNEL = 0xff;
const SCPI_WIRE = { NONE: 0, INT32: 1, NUMBER: 2, BOOL: 3, CHOICE: 4, STRING: 5, BLOCK: 6, CHANNEL_LIST: 7, RAW: 8, LIST: 9 };
const SCPI_NUMBER_SPECIAL = ["", "MIN", "MAX", "DEF", "UP", "DOWN", "NAN", "INF", "NINF", "AUTO"];
const SCPI_ADDRESSING = ["BB3", "CHANNEL_LIST_PARAM", "POWER_CHANNEL_PARAM", "POWER_CHANNEL_SUFFIX", "SLOT_SUFFIX", "SELECTED", "MODULE"];

// eez Value types and units (eez-framework core/value_types.h, core/unit.h)
export const VALUE_TYPE = { BOOLEAN: 2, INT8: 3, UINT8: 4, INT16: 5, UINT16: 6, INT32: 7, UINT32: 8, INT64: 9, UINT64: 10, FLOAT: 11, DOUBLE: 12 };
const VALUE_TYPE_NAMES = { 2: "BOOLEAN", 3: "INT8", 4: "UINT8", 5: "INT16", 6: "UINT16", 7: "INT32", 8: "UINT32", 9: "INT64", 10: "UINT64", 11: "FLOAT", 12: "DOUBLE" };
export const UNIT_NAMES = [
    "", "V", "mV", "A", "mA", "uA", "W", "mW", "s", "ms", "°C", "rpm", "Ω", "kΩ", "MΩ", "%", "Hz", "mHz", "kHz", "MHz",
    "J", "F", "mF", "uF", "nF", "pF", "min", "VA", "VAR", "°", "Vpp", "mVpp", "App", "mApp", "uApp"
];

export function getValueTypeName(valueType) {
    return valueType == null ? "" : VALUE_TYPE_NAMES[valueType] ?? String(valueType);
}

export function getUnitName(unit) {
    return unit === 255 || unit == null ? "" : UNIT_NAMES[unit] ?? `unit ${unit}`;
}

////////////////////////////////////////////////////////////////////////////////

const HEX_VALUES = new Int8Array(128).fill(0);
for (let i = 0; i < 10; i++) {
    HEX_VALUES[48 + i] = i;
}
for (let i = 0; i < 6; i++) {
    HEX_VALUES[97 + i] = 10 + i;
    HEX_VALUES[65 + i] = 10 + i;
}

export function hexToBytes(hex) {
    const n = hex.length >> 1;
    const bytes = new Uint8Array(n);
    for (let i = 0, j = 0; i < n; i++, j += 2) {
        bytes[i] = (HEX_VALUES[hex.charCodeAt(j)] << 4) | HEX_VALUES[hex.charCodeAt(j + 1)];
    }
    return bytes;
}

export function byteToHex(byte) {
    return byte.toString(16).padStart(2, "0");
}

export function bytesToHex(bytes, separator = " ", maxBytes = Infinity) {
    const n = Math.min(bytes.length, maxBytes);
    const parts = new Array(n);
    for (let i = 0; i < n; i++) {
        parts[i] = byteToHex(bytes[i]);
    }
    return parts.join(separator) + (bytes.length > n ? `${separator}…` : "");
}

class TruncatedError extends Error {}

// Little endian reader with bounds check.
export class Reader {
    constructor(bytes, pos = 0) {
        this.bytes = bytes;
        this.view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
        this.pos = pos;
    }
    get remaining() {
        return this.bytes.length - this.pos;
    }
    need(n) {
        if (this.pos + n > this.bytes.length) {
            throw new TruncatedError("truncated");
        }
        const pos = this.pos;
        this.pos += n;
        return pos;
    }
    u8() { return this.view.getUint8(this.need(1)); }
    i8() { return this.view.getInt8(this.need(1)); }
    u16() { return this.view.getUint16(this.need(2), true); }
    i16() { return this.view.getInt16(this.need(2), true); }
    u32() { return this.view.getUint32(this.need(4), true); }
    i32() { return this.view.getInt32(this.need(4), true); }
    f32() { return this.view.getFloat32(this.need(4), true); }
    f64() { return this.view.getFloat64(this.need(8), true); }
    // as numbers, exact up to 2^53
    i64() { return Number(this.view.getBigInt64(this.need(8), true)); }
    u64() { return Number(this.view.getBigUint64(this.need(8), true)); }
    i24() {
        const pos = this.need(3);
        const value = this.bytes[pos] | (this.bytes[pos + 1] << 8) | (this.bytes[pos + 2] << 16);
        return value & 0x800000 ? value - 0x1000000 : value;
    }
    take(n) {
        const pos = this.need(n);
        return this.bytes.subarray(pos, pos + n);
    }
}

export function formatNumber(value, digits = 6) {
    if (typeof value !== "number") {
        return String(value);
    }
    if (Number.isInteger(value)) {
        return String(value);
    }
    if (!Number.isFinite(value)) {
        return String(value);
    }
    return String(Number(value.toPrecision(digits)));
}

function formatFlags(value, names) {
    const set = [];
    for (let i = 0; i < names.length; i++) {
        if (value & (1 << i)) {
            set.push(names[i]);
        }
    }
    return set.length ? set.join("|") : "0";
}

const utf8Decoder = new TextDecoder("utf-8", { fatal: false });

////////////////////////////////////////////////////////////////////////////////
// Module metadata, parsed from the "metadata" records (module.cpp
// logAssetsMetadata)

export class ModuleMetadata {
    constructor(slot, bootRecord) {
        this.slot = slot;
        this.bootRecord = bootRecord;
        this.moduleName = bootRecord?.moduleName ?? "";
        this.moduleBrand = bootRecord?.moduleBrand ?? "";
        this.firmwareVersion = bootRecord?.firmwareVersion ?? "";
        this.lines = [];
        this.channels = [];
        this.moduleFields = []; // index is tag - MODULE_FIELD_TAG_START
        this.scpiMaxMessageSize = 0;
        this.scpiCommands = []; // index is the command id
        this.scpiEnums = [];
        this.pages = [];
        this.ytRateField = "";
        this.section = null;
    }

    get title() {
        return `Slot ${this.slot}: ${this.moduleName || "unknown module"}`;
    }

    addLine(line) {
        this.lines.push(line);

        let m;
        if (!line.startsWith("  ")) {
            this.section = null;
            if ((m = /^Module name: (.*)$/.exec(line))) {
                this.moduleName = m[1];
            } else if ((m = /^Module brand: (.*)$/.exec(line))) {
                this.moduleBrand = m[1];
            } else if ((m = /^Firmware version: ([0-9a-f]+)$/.exec(line))) {
                const version = parseInt(m[1], 16);
                this.firmwareVersion = `${version >> 8}.${version & 0xff}`;
            } else if ((m = /^Channel @n(\d+)$/.exec(line))) {
                this.section = "channel";
                this.channels.push({ index: parseInt(m[1]) - 1, type: "", properties: [] });
            } else if ((line.startsWith("Module fields:") || line.startsWith("Custom fields:"))) {
                this.section = "moduleFields";
            } else if ((m = /^SCPI max message size: (\d+)/.exec(line))) {
                this.scpiMaxMessageSize = parseInt(m[1]);
            } else if (line.startsWith("SCPI commands:")) {
                this.section = "scpiCommands";
            } else if (line.startsWith("SCPI enums:")) {
                this.section = "scpiEnums";
            } else if (line.startsWith("Pages:")) {
                this.section = "pages";
            } else if ((m = /^YT rate field: (.*)$/.exec(line))) {
                this.ytRateField = m[1];
            } else if (line.startsWith("Channels:")) {
                this.section = "channels";
            }
            return;
        }

        const text = line.slice(2);
        if (this.section === "channels") {
            if ((m = /^@n(\d+): (\w+)$/.exec(text))) {
                this.channels.push({ index: parseInt(m[1]) - 1, type: m[2], properties: [] });
            }
        } else if (this.section === "channel") {
            const channel = this.channels[this.channels.length - 1];
            if ((m = /^Type: (\w+)$/.exec(text))) {
                channel.type = m[1];
            } else if ((m = /^([^:]+): (.*)$/.exec(text))) {
                channel.properties.push([m[1], m[2]]);
            }
        } else if (this.section === "moduleFields") {
            m = /^(.*?): tag=(\d+), value_type=(\d+), direction=(\w+), flags=0x([0-9a-f]+), offset=(\d+), size=(\d+), unit=(\d+), max_sample_rate=([^,]*)$/.exec(text);
            if (m) {
                const tag = parseInt(m[2]);
                this.moduleFields[tag - MODULE_FIELD_TAG_START] = {
                    index: tag - MODULE_FIELD_TAG_START,
                    name: m[1],
                    tag,
                    valueType: parseInt(m[3]),
                    direction: m[4],
                    flags: parseInt(m[5], 16),
                    offset: parseInt(m[6]),
                    size: parseInt(m[7]),
                    unit: parseInt(m[8]),
                    maxSampleRate: parseFloat(m[9])
                };
            }
        } else if (this.section === "scpiCommands") {
            m = /^(\d+) (.*?): flags=0x([0-9a-f]+), timeout_ms=(\d+), addressing=(\d+)\/(\d+), params=\[(.*)\], response=\[(.*)\]$/.exec(text);
            if (m) {
                const params = [...m[7].matchAll(/\(types=0x([0-9a-f]+), flags=0x([0-9a-f]+), unit=(\d+), special=0x([0-9a-f]+), enum=(-?\d+)\)/g)].map(p => ({
                    wireTypeMask: parseInt(p[1], 16),
                    flags: parseInt(p[2], 16),
                    unit: parseInt(p[3]),
                    specialMask: parseInt(p[4], 16),
                    enumIndex: parseInt(p[5])
                }));
                const response = [...m[8].matchAll(/\(types=0x([0-9a-f]+), flags=0x([0-9a-f]+), unit=(\d+), enum=(-?\d+)\)/g)].map(p => ({
                    wireTypeMask: parseInt(p[1], 16),
                    flags: parseInt(p[2], 16),
                    unit: parseInt(p[3]),
                    enumIndex: parseInt(p[4])
                }));
                this.scpiCommands[parseInt(m[1])] = {
                    id: parseInt(m[1]),
                    pattern: m[2],
                    flags: parseInt(m[3], 16),
                    timeoutMs: parseInt(m[4]),
                    addressing: SCPI_ADDRESSING[parseInt(m[5])] ?? m[5],
                    addressingIndex: parseInt(m[6]),
                    params,
                    response
                };
            }
        } else if (this.section === "scpiEnums") {
            if ((m = /^(\d+): (.*)$/.exec(text))) {
                const members = m[2].split(", ").filter(s => s).map(s => {
                    const eq = s.lastIndexOf("=");
                    return { name: s.slice(0, eq), value: parseInt(s.slice(eq + 1)) };
                });
                this.scpiEnums[parseInt(m[1])] = members;
            }
        } else if (this.section === "pages") {
            if ((m = /^(\d+): (.*)$/.exec(text))) {
                this.pages.push({ id: parseInt(m[1]), name: m[2] });
            }
        }
    }

    getModuleField(tag) {
        return this.moduleFields[tag - MODULE_FIELD_TAG_START];
    }

    getEnumName(enumIndex, value) {
        const members = enumIndex >= 0 ? this.scpiEnums[enumIndex] : undefined;
        return members?.find(member => member.value === value)?.name;
    }
}

export function getFieldName(tag, meta) {
    if (tag >= MODULE_FIELD_TAG_START) {
        return meta?.getModuleField(tag)?.name ?? `MODULE_FIELD_${tag - MODULE_FIELD_TAG_START}`;
    }
    return getTagName(tag);
}

////////////////////////////////////////////////////////////////////////////////
// Field values
//
// decodeValue returns:
//   text    one line summary
//   props   [[name, text], ...] details
//   values  {name: number} numeric values (for the charts)
//   samples FIELD_SAMPLES: decoded samples
//   chunk   SCPI_REQUEST / SCPI_RESPONSE: chunk header and data

export function decodeValue(tag, bytes, meta) {
    try {
        return decodeValueUnchecked(tag, bytes, meta);
    } catch (e) {
        if (e instanceof TruncatedError) {
            return { text: `truncated value: ${bytesToHex(bytes, " ", 32)}`, error: true };
        }
        throw e;
    }
}

function single(name, value, text) {
    return { text: text ?? formatNumber(value), values: { [name]: value } };
}

function decodeValueUnchecked(tag, bytes, meta) {
    const r = new Reader(bytes);

    switch (tag) {
        case TAG.ASSETS:
            return { text: bytes.length ? `${bytes.length} B of assets` : "request" };

        case TAG.SYNC:
        case TAG.SYNC_ACK:
            return single("seq", r.u32(), undefined);

        case TAG.SCPI_REQUEST:
        case TAG.SCPI_RESPONSE:
            return decodeScpiChunk(tag, r, meta);

        case TAG.TRIGGER_STATE: {
            const state = r.u8();
            return single("state", state, TRIGGER_STATES[state] ?? String(state));
        }

        case TAG.TRIGGER_MODULE_FLAGS: {
            const flags = r.u8();
            return single("flags", flags, flags & 1 ? "ARMED" : "0");
        }

        case TAG.DATETIME: {
            const seconds = r.u32();
            // local time of BB3+, seconds since 1970
            const text = new Date(seconds * 1000).toISOString().replace("T", " ").replace(".000Z", "");
            return single("datetime", seconds, text);
        }

        case TAG.TRIGGER_EXECUTION:
        case TAG.TRIGGER_FINISHED:
            return single("execution", r.u32());

        case TAG.TRIGGER_ERROR:
            return single("error", r.i16());

        case TAG.RESET:
        case TAG.SYNC_REQUEST:
        case TAG.ALL_OUTPUTS_OFF:
            return { text: bytes.length ? bytesToHex(bytes) : "" };

        case TAG.INHIBIT:
            return single("inhibited", r.u8());

        case TAG.FIELD_STREAM: {
            const fieldIndex = r.u16();
            const generation = r.u8();
            const flags = r.u8();
            const period = r.f32();
            const name = getFieldName(MODULE_FIELD_TAG_START + fieldIndex, meta);
            return {
                text: period > 0
                    ? `${name} gen ${generation} period ${formatPeriod(period)}${flags & 1 ? " START_ON_SYNC" : ""}`
                    : `${name} gen ${generation} stop`,
                props: [["field", `${name} (${fieldIndex})`], ["generation", generation], ["flags", flags & 1 ? "START_ON_SYNC" : flags], ["period", formatPeriod(period)]],
                values: { period }
            };
        }

        case TAG.FIELD_SAMPLES: {
            const samples = decodeSamples(bytes, meta);
            const last = samples.seq + samples.count - 1;
            let min = Infinity;
            let max = -Infinity;
            for (const v of samples.values) {
                if (v < min) min = v;
                if (v > max) max = v;
            }
            return {
                text: `${samples.fieldName} gen ${samples.generation} seq ${samples.seq}..${last} (${samples.count}) ${SAMPLE_FORMAT_NAMES[samples.format] ?? samples.format} ${formatPeriod(samples.period)}` +
                    (samples.values.length ? ` [${formatNumber(min, 5)} … ${formatNumber(max, 5)}]` : "") +
                    (samples.truncated ? " truncated" : ""),
                props: [
                    ["field", `${samples.fieldName} (${samples.fieldIndex})`],
                    ["generation", samples.generation],
                    ["format", SAMPLE_FORMAT_NAMES[samples.format] ?? samples.format],
                    ["count", samples.count],
                    ["seq", `${samples.seq} .. ${last}`],
                    ["period", formatPeriod(samples.period)],
                    ...(samples.format === SAMPLE_FORMAT.INT16 || samples.format === SAMPLE_FORMAT.INT24
                        ? [["transform", `${formatNumber(samples.offset)} + ${formatNumber(samples.scale)} * raw`]] : []),
                    ["min / max", samples.values.length ? `${formatNumber(min)} / ${formatNumber(max)}` : ""],
                    ["values", Array.from(samples.values.subarray(0, 64), v => formatNumber(v, 5)).join(", ") + (samples.values.length > 64 ? ", …" : "")]
                ],
                samples
            };
        }

        case TAG.FIELD_SYNC: {
            const seq = r.u32();
            const count = r.u8();
            r.take(3);
            const entries = [];
            for (let i = 0; i < count; i++) {
                const fieldIndex = r.u16();
                const generation = r.u8();
                const flags = r.u8();
                const sampleSeq = r.u32();
                const fraction = r.f32();
                entries.push({ fieldIndex, generation, flags, seq: sampleSeq, fraction });
            }
            return {
                text: `seq ${seq}: ` + entries.map(e => `${getFieldName(MODULE_FIELD_TAG_START + e.fieldIndex, meta)} gen ${e.generation} seq ${e.seq}+${formatNumber(e.fraction, 3)}${e.flags & 1 ? " STARTED" : ""}`).join(", "),
                values: { seq }
            };
        }

        case TAG.POWER_STATE: {
            const state = {
                u_set: r.f32(),
                i_set: r.f32(),
                u_mon: r.f32(),
                i_mon: r.f32(),
                u_mon_last: r.f32(),
                i_mon_last: r.f32(),
                temperature: r.f32(),
                flags: r.u32(),
                ques_bits: r.u16(),
                oper_bits: r.u16()
            };
            return {
                text: `U ${formatNumber(state.u_mon, 5)} V / ${formatNumber(state.u_set, 5)} V, I ${formatNumber(state.i_mon, 5)} A / ${formatNumber(state.i_set, 5)} A, ${formatFlags(state.flags, POWER_STATE_FLAGS)}`,
                props: [
                    ["u_set", `${formatNumber(state.u_set)} V`],
                    ["i_set", `${formatNumber(state.i_set)} A`],
                    ["u_mon", `${formatNumber(state.u_mon)} V`],
                    ["i_mon", `${formatNumber(state.i_mon)} A`],
                    ["u_mon_last", `${formatNumber(state.u_mon_last)} V`],
                    ["i_mon_last", `${formatNumber(state.i_mon_last)} A`],
                    ["temperature", `${formatNumber(state.temperature)} °C`],
                    ["flags", `0x${state.flags.toString(16)} ${formatFlags(state.flags, POWER_STATE_FLAGS)}`],
                    ["ques_bits", `0x${state.ques_bits.toString(16)}`],
                    ["oper_bits", `0x${state.oper_bits.toString(16)}`]
                ],
                values: state
            };
        }

        case TAG.POWER_CHANNEL_INDEX: {
            const index = r.u8();
            return single("index", index, `CH${index + 1}`);
        }

        case TAG.POWER_LIST_REQUEST: {
            const firstStep = r.u32();
            const numPoints = r.u8();
            return { text: `steps ${firstStep}..${firstStep + numPoints - 1} (${numPoints})`, values: { firstStep, numPoints } };
        }

        case TAG.POWER_LIST_POINTS: {
            const numSteps = r.u32();
            const maxCurrent = r.f32();
            const firstU = r.f32();
            const firstI = r.f32();
            const lastU = r.f32();
            const lastI = r.f32();
            const firstStep = r.u32();
            const numPoints = r.u8();
            const points = [];
            for (let i = 0; i < numPoints; i++) {
                points.push([r.f32(), r.f32(), r.f32()]);
            }
            return {
                text: `steps ${numSteps || "∞"}, points ${firstStep}..${firstStep + numPoints - 1}: ` +
                    points.slice(0, 8).map(p => `${formatNumber(p[0], 4)} V ${formatNumber(p[1], 4)} A ${formatNumber(p[2], 4)} s`).join("; ") + (points.length > 8 ? "; …" : ""),
                props: [
                    ["number of steps", numSteps || "infinite"],
                    ["max current", `${formatNumber(maxCurrent)} A`],
                    ["first step", `${formatNumber(firstU)} V, ${formatNumber(firstI)} A`],
                    ["last step", `${formatNumber(lastU)} V, ${formatNumber(lastI)} A`],
                    ...points.map((p, i) => [`step ${firstStep + i}`, `${formatNumber(p[0])} V, ${formatNumber(p[1])} A, ${formatNumber(p[2])} s`])
                ],
                values: { firstStep, numPoints }
            };
        }

        case TAG.POWER_EVENT: {
            const event = r.u16();
            return single("event", event, POWER_EVENTS[event] ?? String(event));
        }

        case TAG.CHANNEL_VALUE: {
            const value = r.f32();
            const min = r.f32();
            const max = r.f32();
            const unit = BB3_UNITS[r.u8()] ?? "";
            const withUnit = v => (unit ? `${formatNumber(v)} ${unit}` : formatNumber(v));
            return {
                text: `${withUnit(value)} (${withUnit(min)} .. ${withUnit(max)})`,
                values: { value, min, max }
            };
        }

        case TAG.DIAG_ADC_SPS_RATE:
        case TAG.DIAG_SPI_TRANSFER_RATE: {
            const rate = r.u32();
            return single("rate", rate, `${rate} /s`);
        }
    }

    if (tag >= MODULE_FIELD_TAG_START) {
        return decodeModuleField(meta?.getModuleField(tag), bytes, r);
    }

    return { text: bytesToHex(bytes, " ", 64) };
}

const MODULE_FIELD_READERS = {
    [VALUE_TYPE.FLOAT]: [4, r => r.f32()],
    [VALUE_TYPE.DOUBLE]: [8, r => r.f64()],
    [VALUE_TYPE.INT32]: [4, r => r.i32()],
    [VALUE_TYPE.UINT32]: [4, r => r.u32()],
    [VALUE_TYPE.INT64]: [8, r => r.i64()],
    [VALUE_TYPE.UINT64]: [8, r => r.u64()],
    [VALUE_TYPE.INT16]: [2, r => r.i16()],
    [VALUE_TYPE.UINT16]: [2, r => r.u16()],
    [VALUE_TYPE.INT8]: [1, r => r.i8()],
    [VALUE_TYPE.UINT8]: [1, r => r.u8()],
    [VALUE_TYPE.BOOLEAN]: [1, r => r.u8()]
};

function decodeModuleField(field, bytes, r) {
    const reader = field ? MODULE_FIELD_READERS[field.valueType] : undefined;
    if (reader && bytes.length === reader[0]) {
        const value = reader[1](r);
        const unit = getUnitName(field.unit);
        return single("value", value, unit ? `${formatNumber(value)} ${unit}` : undefined);
    }

    // Unknown field (no metadata) or type: by the size. 4 bytes: the integer,
    // or the float if its bit pattern is a plausible float (the small
    // integers are denormal floats, the floats are large integers), the same
    // for 8 bytes (double or int64).
    if (bytes.length === 1) {
        const value = r.u8();
        return { text: String(value), values: { value } };
    }
    if (bytes.length === 2) {
        const value = r.i16();
        return { text: String(value), values: { value } };
    }
    if (bytes.length === 8) {
        const int = r.i64();
        const double = new DataView(bytes.buffer, bytes.byteOffset, 8).getFloat64(0, true);
        const isDouble = double !== 0 && Math.abs(double) > 1e-300 && Math.abs(double) < 1e300 && Math.abs(int) > 0xffffffffffff;
        const value = isDouble ? double : int;
        return {
            text: `${formatNumber(value)}${isDouble ? "d" : ""}`,
            props: [["int64", int], ["double", formatNumber(double)]],
            values: { value }
        };
    }
    if (bytes.length === 4) {
        const int = r.i32();
        const float = new DataView(bytes.buffer, bytes.byteOffset, 4).getFloat32(0, true);
        const isFloat = float !== 0 && Math.abs(float) > 1e-30 && Math.abs(float) < 1e30 && Math.abs(int) > 0xffffff;
        const value = isFloat ? float : int;
        return {
            text: `${formatNumber(value)}${isFloat ? "f" : ""}`,
            props: [["int32", int], ["float", formatNumber(float)]],
            values: { value }
        };
    }
    return { text: bytesToHex(bytes, " ", 64) };
}

function formatPeriod(period) {
    if (!(period > 0)) {
        return String(period);
    }
    if (period < 1e-3) {
        return `${formatNumber(period * 1e6, 4)} µs (${formatNumber(1 / period, 5)} SPS)`;
    }
    if (period < 1) {
        return `${formatNumber(period * 1e3, 4)} ms (${formatNumber(1 / period, 5)} SPS)`;
    }
    return `${formatNumber(period, 4)} s`;
}

////////////////////////////////////////////////////////////////////////////////
// FIELD_SAMPLES

export function decodeSamples(bytes, meta) {
    const r = new Reader(bytes);
    const fieldIndex = r.u16();
    const generation = r.u8();
    const format = r.u8();
    r.u8(); // flags
    r.u8(); // reserved
    const count = r.u16();
    const seq = r.u32();
    const period = r.f32();

    let offset = 0;
    let scale = 1;
    if (format === SAMPLE_FORMAT.INT16 || format === SAMPLE_FORMAT.INT24) {
        offset = r.f32();
        scale = r.f32();
    }

    const sampleSize = SAMPLE_SIZES[format] ?? 4;
    const available = Math.min(count, Math.floor(r.remaining / sampleSize));
    const values = new Float64Array(available);
    for (let i = 0; i < available; i++) {
        switch (format) {
            case SAMPLE_FORMAT.INT16:
                values[i] = offset + scale * r.i16();
                break;
            case SAMPLE_FORMAT.INT24:
                values[i] = offset + scale * r.i24();
                break;
            case SAMPLE_FORMAT.UINT8:
                values[i] = r.u8();
                break;
            default:
                values[i] = r.f32();
        }
    }

    return {
        fieldIndex,
        fieldName: getFieldName(MODULE_FIELD_TAG_START + fieldIndex, meta),
        generation,
        format,
        count,
        seq,
        period,
        offset,
        scale,
        values,
        truncated: available < count
    };
}

////////////////////////////////////////////////////////////////////////////////
// SCPI forwarded to the module

function decodeScpiChunk(tag, r, meta) {
    const id = r.u16();
    const flags = r.u8();
    r.u8();
    const total = r.u32();
    const offset = r.u32();
    const data = r.take(r.remaining);

    const chunk = { id, flags, first: !!(flags & SCPI_CHUNK_FIRST), last: !!(flags & SCPI_CHUNK_LAST), total, offset, data };
    const flagsText = [chunk.first ? "FIRST" : "", chunk.last ? "LAST" : ""].filter(s => s).join("|");

    let text = `id ${id} ${flagsText} ${offset}+${data.length}/${total}`;
    let props = [["request id", id], ["flags", flagsText || "0"], ["offset", offset], ["length", data.length], ["total", total]];

    // body in one chunk
    if (chunk.first && chunk.last && offset === 0 && data.length === total) {
        const body = tag === TAG.SCPI_REQUEST ? decodeScpiRequest(data, meta) : decodeScpiResponse(data, meta, undefined);
        text = `id ${id}: ${body.text}`;
        props = props.concat(body.props);
    }

    return { text, props, chunk };
}

function readWireValue(r, enumInfo) {
    const type = r.u8();
    switch (type) {
        case SCPI_WIRE.NONE:
            return "(none)";
        case SCPI_WIRE.INT32:
            return String(r.i32());
        case SCPI_WIRE.NUMBER: {
            const special = r.u8();
            const value = r.f64();
            return special ? SCPI_NUMBER_SPECIAL[special] ?? `special ${special}` : formatNumber(value, 9);
        }
        case SCPI_WIRE.BOOL:
            return r.u8() ? "ON" : "OFF";
        case SCPI_WIRE.CHOICE: {
            const value = r.i32();
            const name = enumInfo ? enumInfo.meta?.getEnumName(enumInfo.enumIndex, value) : undefined;
            return name ? `${name} (${value})` : `choice ${value}`;
        }
        case SCPI_WIRE.STRING:
        case SCPI_WIRE.RAW: {
            const length = r.u16();
            const text = utf8Decoder.decode(r.take(length));
            return type === SCPI_WIRE.STRING ? JSON.stringify(text) : text;
        }
        case SCPI_WIRE.BLOCK: {
            const length = r.u32();
            const block = r.take(length);
            return `block ${length} B: ${bytesToHex(block, " ", 16)}`;
        }
        case SCPI_WIRE.CHANNEL_LIST: {
            const count = r.u8();
            const channels = Array.from(r.take(count), c => c + 1);
            return `(@n${channels.join(",")})`;
        }
        case SCPI_WIRE.LIST: {
            const count = r.u16();
            const items = [];
            for (let i = 0; i < count; i++) {
                items.push(readWireValue(r, enumInfo));
            }
            return `[${items.join(", ")}]`;
        }
    }
    throw new TruncatedError(`unknown wire type ${type}`);
}

export function decodeScpiRequest(data, meta) {
    const r = new Reader(data);
    try {
        const commandId = r.u16();
        const localChannel = r.u8();
        const numSuffixes = r.u8();
        const suffixes = [];
        for (let i = 0; i < numSuffixes; i++) {
            suffixes.push(r.i32());
        }
        const command = meta?.scpiCommands[commandId];
        const numParams = r.u8();
        const params = [];
        for (let i = 0; i < numParams; i++) {
            const paramMeta = command?.params[i];
            params.push(readWireValue(r, paramMeta ? { meta, enumIndex: paramMeta.enumIndex } : undefined));
        }
        const pattern = command?.pattern ?? `command ${commandId}`;
        const channelText = localChannel === SCPI_NO_CHANNEL ? "" : ` @n${localChannel + 1}`;
        const suffixesText = suffixes.length ? ` suffixes ${suffixes.join(",")}` : "";
        return {
            commandId,
            command,
            text: `${pattern}${channelText}${suffixesText}${params.length ? " " + params.join(", ") : ""}`,
            props: [
                ["command", `${pattern} (${commandId})`],
                ["channel", localChannel === SCPI_NO_CHANNEL ? "none" : `@n${localChannel + 1}`],
                ["suffixes", suffixes.join(", ")],
                ...params.map((p, i) => [`param ${i + 1}`, p])
            ]
        };
    } catch (e) {
        if (e instanceof TruncatedError) {
            return { text: `invalid request: ${bytesToHex(data, " ", 32)}`, props: [] };
        }
        throw e;
    }
}

export function decodeScpiResponse(data, meta, command) {
    const r = new Reader(data);
    try {
        const numErrors = r.u8();
        const errors = [];
        for (let i = 0; i < numErrors; i++) {
            errors.push(r.i16());
        }
        const numItems = r.u16();
        const items = [];
        for (let i = 0; i < numItems; i++) {
            const itemMeta = command?.response[i] ?? command?.response[command.response.length - 1];
            items.push(readWireValue(r, itemMeta ? { meta, enumIndex: itemMeta.enumIndex } : undefined));
        }
        const text = (errors.length ? `errors ${errors.join(",")}` : "") +
            (errors.length && items.length ? ", " : "") +
            (items.length ? items.join(", ") : errors.length ? "" : "OK");
        return {
            errors,
            items,
            text,
            props: [["errors", errors.join(", ")], ...items.map((item, i) => [`item ${i + 1}`, item])]
        };
    } catch (e) {
        if (e instanceof TruncatedError) {
            return { errors: [], items: [], text: `invalid response: ${bytesToHex(data, " ", 32)}`, props: [] };
        }
        throw e;
    }
}

////////////////////////////////////////////////////////////////////////////////
// Frames

// Fields of the frame, up to BB3_FIELD_TAG_NONE. A field longer than the rest
// of the frame (assets) is truncated.
export function parseFields(bytes) {
    const fields = [];
    let pos = 0;
    while (pos + FIELD_HEADER_SIZE <= bytes.length) {
        const tag = bytes[pos] | (bytes[pos + 1] << 8);
        const length = (bytes[pos + 2] | (bytes[pos + 3] << 8) | (bytes[pos + 4] << 16) | (bytes[pos + 5] << 24)) >>> 0;
        if (tag === TAG.NONE) {
            break;
        }
        const valueOffset = pos + FIELD_HEADER_SIZE;
        const available = bytes.length - valueOffset;
        if (length > available) {
            fields.push({ offset: pos, tag, length, valueOffset, valueLength: available, truncated: true });
            break;
        }
        fields.push({ offset: pos, tag, length, valueOffset, valueLength: length, truncated: false });
        pos = valueOffset + length;
    }
    return fields;
}

// Decodes the field: name, channel index and value.
export function decodeField(field, bytes, meta) {
    let value = bytes.subarray(field.valueOffset, field.valueOffset + field.valueLength);
    field.ch = undefined;
    if (hasChannelIndex(field.tag) && value.length >= 1 && !field.truncated) {
        field.ch = value[0];
        value = value.subarray(1);
    }
    field.name = getFieldName(field.tag, meta);
    field.value = value;
    field.decoded = field.truncated
        ? { text: `${field.length} B, continues in the next frames` }
        : decodeValue(field.tag, value, meta);
    return field;
}

// Decodes all the fields of the frame. assetsData: the frame is a part of the
// assets, not fields.
export function decodeFrame(bytes, meta, assetsData) {
    if (assetsData) {
        return { bytes, fields: [], assetsData: true };
    }
    const fields = parseFields(bytes);
    for (const field of fields) {
        decodeField(field, bytes, meta);
    }
    return { bytes, fields, assetsData: false };
}

// Field key for comparing the frames and for the field series.
export function getFieldKey(tag, ch) {
    return ch === undefined ? String(tag) : `${tag}:${ch}`;
}

export function formatFieldName(name, ch) {
    return ch === undefined ? name : `${name}[${ch}]`;
}
