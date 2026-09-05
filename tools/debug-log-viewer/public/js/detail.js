// Details of the selected record. Module frames: the fields (decoded), the hex
// dump with the fields marked and the comparison with the previous frame of
// the same slot and direction.

import * as P from "./protocol.js";
import { getFrame, getFieldRecordValue, getSeverity, toJson, formatDuration, LEVEL_NAMES } from "./model.js";
import { el } from "./widgets.js";

const NUM_FIELD_COLORS = 6;

// ctx: {model, scpiErrors, compareFrames, setCompareFrames(value),
//       selectRecord(index), showModule(meta), plotField(field)}
export function renderDetail(container, r, ctx) {
    container.replaceChildren();
    if (!r) {
        container.append(el("div", { class: "empty" }, "Select a record."));
        return;
    }

    container.append(renderHeader(r, ctx));

    // keys shown in the view of the record type are not in the properties
    let shownKeys = [];
    if (r.cat === "module" && r.type === "frame") {
        container.append(renderFrame(r, ctx));
        shownKeys = ["len"];
    } else if (r.cat === "module" && r.type === "field") {
        container.append(renderFieldRecord(r, ctx));
        shownKeys = ["tag", "name", "ch", "len", "value"];
    } else if (r.cat === "scpi") {
        container.append(renderScpi(r, ctx));
        shownKeys = ["src", "cmd", "out", "outLength", "errors", "durationUs"];
    }

    container.append(renderProperties(r, shownKeys));
}

function renderHeader(r, ctx) {
    const items = [
        ["#", r._i + 1],
        ["time", r.time],
        ["us", r.us],
        ["level", `${r.level} (${LEVEL_NAMES[r.level] ?? "?"})`],
        ["category", r.cat],
        ["severity", getSeverity(r)],
        r.slot !== undefined ? ["slot", r.slot] : null,
        r.type !== undefined ? ["type", r.type] : null,
        r.dir !== undefined ? ["dir", r.dir] : null,
        ["file", ctx.model.getSourceName(r)]
    ].filter(item => item);

    const header = el("div", { class: `detail-header sev-${getSeverity(r)}` },
        items.map(([name, value]) => el("span", { class: "detail-item" }, el("span", { class: "detail-name" }, name), " ", String(value)))
    );

    if (r._meta) {
        header.append(el("button", { class: "link", onclick: () => ctx.showModule(r._meta), title: "Module metadata" }, r._meta.title));
    }
    if (typeof r.msg === "string" && r.msg) {
        return el("div", {}, header, el("div", { class: "detail-msg" }, r.msg));
    }
    return header;
}

function renderProperties(r, shownKeys) {
    const COMMON = new Set(["time", "us", "level", "cat", "sev", "slot", "type", "dir", "msg", "data", ...shownKeys]);
    const rows = Object.entries(r)
        .filter(([key]) => !key.startsWith("_") && !COMMON.has(key))
        .map(([key, value]) => el("tr", {}, el("th", {}, key), el("td", {}, typeof value === "object" ? JSON.stringify(value) : String(value))));

    const raw = el("details", { class: "raw" }, el("summary", {}, "JSON"), el("pre", {}, toJson(r, 2)));
    if (!rows.length) {
        return raw;
    }
    return el("div", {}, el("table", { class: "props" }, el("tbody", {}, rows)), raw);
}

function renderScpi(r, ctx) {
    const rows = [
        ["source", r.src],
        ["command", el("code", {}, r.cmd ?? "")],
        r.out !== undefined ? ["output", el("pre", { class: "inline" }, r.out + (r.outLength ? `\n… ${r.outLength} B in total` : ""))] : null,
        Array.isArray(r.errors) && r.errors.length
            ? ["errors", el("div", {}, r.errors.map(code => el("div", { class: "sev-error" }, `${code} ${ctx.scpiErrors[code] ?? ""}`)))]
            : null,
        ["duration", formatDuration(r.durationUs)]
    ].filter(row => row);
    return el("table", { class: "props" }, el("tbody", {}, rows.map(([name, value]) => el("tr", {}, el("th", {}, name), el("td", {}, value)))));
}

function renderFieldRecord(r, ctx) {
    const decoded = getFieldRecordValue(r);
    const name = P.formatFieldName(r.name ?? P.getTagName(r.tag), r.ch);
    const section = el("div", { class: "section" },
        el("div", { class: "section-title" },
            `${r.dir === "tx" ? "Sent" : "Received"} field ${name} (tag ${r.tag}, ${r.len} B)`,
            el("button", { class: "link", onclick: () => ctx.plotField({ slot: r.slot, dir: r.dir, tag: r.tag, ch: r.ch }) }, "plot")
        ),
        el("div", { class: "field-value" }, decoded.text)
    );
    if (decoded.props) {
        section.append(renderPropsTable(decoded.props));
    }
    if (typeof r.data === "string") {
        section.append(renderHexDump(P.hexToBytes(r.data), null));
    }
    return section;
}

function renderPropsTable(props) {
    return el("table", { class: "props" }, el("tbody", {},
        props.map(([name, value]) => el("tr", {}, el("th", {}, name), el("td", {}, String(value))))
    ));
}

////////////////////////////////////////////////////////////////////////////////
// Frames

function findFrame(model, r, direction, sameDir) {
    const records = model.records;
    for (let i = r._i + direction; i >= 0 && i < records.length; i += direction) {
        const other = records[i];
        if (other.cat === "module" && other.type === "frame" && other.slot === r.slot && (!sameDir || other.dir === r.dir)) {
            return other;
        }
    }
    return null;
}

function fieldBytesHex(frame, field) {
    return P.bytesToHex(frame.bytes.subarray(field.valueOffset, field.valueOffset + field.valueLength), "");
}

// status of each field ("new", "changed" or "") and the removed fields
function compareFrames(frame, prevFrame) {
    const prevFields = new Map();
    for (const field of prevFrame.fields) {
        prevFields.set(P.getFieldKey(field.tag, field.ch), field);
    }
    const status = frame.fields.map(field => {
        const key = P.getFieldKey(field.tag, field.ch);
        const prev = prevFields.get(key);
        prevFields.delete(key);
        if (!prev) {
            return "new";
        }
        return fieldBytesHex(prevFrame, prev) === fieldBytesHex(frame, field) ? "" : "changed";
    });
    return { status, removed: [...prevFields.values()] };
}

function renderFrame(r, ctx) {
    const frame = getFrame(r);
    const section = el("div", { class: "section frame" });

    const prev = findFrame(ctx.model, r, -1, true);
    const next = findFrame(ctx.model, r, 1, true);
    const nav = el("div", { class: "section-title" },
        `${r.dir === "tx" ? "Sent" : "Received"} frame, slot ${r.slot}, ${r.len} B` + (frame.assetsData ? ", assets data" : `, ${frame.fields.length} fields`),
        el("span", { class: "spacer" }),
        el("button", { disabled: !prev, onclick: () => prev && ctx.selectRecord(prev._i), title: `Previous ${r.dir} frame of slot ${r.slot}` }, `◀ prev ${r.dir}`),
        el("button", { disabled: !next, onclick: () => next && ctx.selectRecord(next._i), title: `Next ${r.dir} frame of slot ${r.slot}` }, `next ${r.dir} ▶`),
        el("label", { class: "check", title: `Compare with the previous ${r.dir} frame of slot ${r.slot}` },
            el("input", { type: "checkbox", checked: ctx.compareFrames, onchange: event => ctx.setCompareFrames(event.target.checked) }),
            "compare"
        )
    );
    section.append(nav);

    if (frame.assetsData) {
        section.append(el("div", { class: "note" }, "Part of the module assets (the assets field continues from the start of each frame)."));
        section.append(renderHexDump(frame.bytes, null));
        return section;
    }

    let comparison = null;
    if (ctx.compareFrames && prev && !prev._assetsData) {
        comparison = compareFrames(frame, getFrame(prev));
    }

    const table = el("table", { class: "fields" });
    table.append(el("thead", {}, el("tr", {},
        el("th", {}, "#"), el("th", {}, "offset"), el("th", {}, "tag"), el("th", {}, "name"), el("th", {}, "len"),
        comparison ? el("th", {}, "") : null,
        el("th", { class: "wide" }, "value"), el("th", {}, "")
    )));
    const tbody = el("tbody");
    table.append(tbody);

    frame.fields.forEach((field, k) => {
        const status = comparison?.status[k];
        const row = el("tr", { class: `field-row f${k % NUM_FIELD_COLORS}${status === "" ? " unchanged" : ""}`, dataset: { f: k } },
            el("td", {}, k + 1),
            el("td", { class: "num" }, field.offset),
            el("td", { class: "num" }, field.tag),
            el("td", {}, P.formatFieldName(field.name, field.ch)),
            el("td", { class: "num" }, field.length),
            comparison ? el("td", {}, status ? el("span", { class: `badge ${status}` }, status) : "") : null,
            el("td", { class: "wide" }, field.decoded.text),
            el("td", {}, field.truncated ? "" : el("button", {
                class: "link",
                title: "Plot the values of this field",
                onclick: event => {
                    event.stopPropagation();
                    ctx.plotField({ slot: r.slot, dir: r.dir, tag: field.tag, ch: field.ch });
                }
            }, "plot"))
        );
        tbody.append(row);
        if (field.decoded.props) {
            const detailRow = el("tr", { class: "field-props", hidden: true },
                el("td", { colspan: comparison ? 8 : 7 }, renderPropsTable(field.decoded.props)));
            row.addEventListener("click", () => {
                detailRow.hidden = !detailRow.hidden;
            });
            row.classList.add("expandable");
            tbody.append(detailRow);
        }
    });
    section.append(table);

    if (comparison?.removed.length) {
        section.append(el("div", { class: "note" }, `Not in this frame (in the previous one): ${comparison.removed.map(f => P.formatFieldName(f.name, f.ch)).join(", ")}`));
    }
    if (ctx.compareFrames && !prev) {
        section.append(el("div", { class: "note" }, "No previous frame to compare with."));
    }

    const usedLength = frame.fields.length ? frame.fields[frame.fields.length - 1].valueOffset + frame.fields[frame.fields.length - 1].valueLength : 0;
    if (usedLength < frame.bytes.length) {
        section.append(el("div", { class: "note" }, `${frame.bytes.length - usedLength} B after the fields`));
    }

    const hexDump = renderHexDump(frame.bytes, frame.fields);
    section.append(hexDump);

    // the field and its bytes are highlighted together
    const highlight = (k, on) => {
        for (const element of section.querySelectorAll(`[data-f="${k}"]`)) {
            element.classList.toggle("hl", on);
        }
    };
    section.addEventListener("mouseover", event => {
        const target = event.target.closest("[data-f]");
        if (target) {
            highlight(target.dataset.f, true);
        }
    });
    section.addEventListener("mouseout", event => {
        const target = event.target.closest("[data-f]");
        if (target) {
            highlight(target.dataset.f, false);
        }
    });

    return section;
}

// 16 bytes per line, the bytes of field k have class f<k % 6>, the field
// header bytes also "h".
function renderHexDump(bytes, fields) {
    const owner = new Int16Array(bytes.length).fill(-1);
    const header = new Uint8Array(bytes.length);
    if (fields) {
        fields.forEach((field, k) => {
            for (let i = field.offset; i < field.valueOffset + field.valueLength; i++) {
                owner[i] = k;
            }
            for (let i = field.offset; i < field.valueOffset; i++) {
                header[i] = 1;
            }
        });
    }

    const dump = el("div", { class: "hexdump" });
    for (let lineStart = 0; lineStart < bytes.length; lineStart += 16) {
        const line = el("div", { class: "hex-line" }, el("span", { class: "hex-offset" }, lineStart.toString(16).padStart(4, "0")));
        const hex = el("span", { class: "hex-bytes" });
        let ascii = "";
        for (let i = lineStart; i < Math.min(lineStart + 16, bytes.length); i++) {
            const k = owner[i];
            const byte = el("span", { class: k >= 0 ? `b f${k % NUM_FIELD_COLORS}${header[i] ? " h" : ""}` : "b" }, P.byteToHex(bytes[i]));
            if (k >= 0) {
                byte.dataset.f = k;
            }
            hex.append(byte);
            ascii += bytes[i] >= 32 && bytes[i] < 127 ? String.fromCharCode(bytes[i]) : ".";
        }
        line.append(hex, el("span", { class: "hex-ascii" }, ascii));
        dump.append(line);
    }
    return dump;
}
