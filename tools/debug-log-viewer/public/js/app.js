// BB3+ debug log viewer: the log files from the server (server.mjs) or opened
// in the browser, the list of the records with the filters and the details
// of the selected record, and the analysis of the module communication.

import * as P from "./protocol.js";
import {
    LogModel, Filter, SEVERITIES, LEVEL_NAMES, applyFilter, readStream, getSeverity, getSummary, clearFrameCache, formatDuration
} from "./model.js";
import { el, VirtualList, Overview } from "./widgets.js";
import { renderDetail } from "./detail.js";
import { analyze, renderModules, renderFrames, renderFields, renderStreams, renderScpi } from "./analysis.js";

const ROW_HEIGHT = 22;
const FOLLOW_PERIOD_MS = 1000;
const LOG_LIST_PERIOD_MS = 5000;

const $ = id => document.getElementById(id);

const model = new LogModel();
const filter = new Filter();

const state = {
    filtered: [], // indexes of the shown records
    selected: -1, // index of the selected record
    view: "log",
    analysisTab: "frames",
    analysis: null,
    analysisKey: null,
    analysisPromise: null,
    analysisState: { fields: {}, streams: {}, module: null },
    dataVersion: 0,
    scpiErrors: {},
    server: false,
    serverDirs: [],
    session: null, // loaded session from the server
    follow: false,
    followBusy: false,
    newRecords: 0, // followed records below the visible part of the list
    loading: false,
    compareFrames: loadSetting("compareFrames", true)
};

function loadSetting(name, defaultValue) {
    try {
        const value = localStorage.getItem(`debug-log-viewer.${name}`);
        return value === null ? defaultValue : JSON.parse(value);
    } catch {
        return defaultValue;
    }
}

function saveSetting(name, value) {
    try {
        localStorage.setItem(`debug-log-viewer.${name}`, JSON.stringify(value));
    } catch {
        // private mode
    }
}

////////////////////////////////////////////////////////////////////////////////
// Status and progress

function setProgress(text) {
    const progress = $("progress");
    progress.textContent = text ?? "";
    progress.hidden = !text;
}

function formatSize(bytes) {
    if (bytes < 1024) return `${bytes} B`;
    if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} kB`;
    return `${(bytes / 1024 / 1024).toFixed(1)} MB`;
}

function updateStatus() {
    const r = model.records[state.selected];
    const span = model.records.length ? formatDuration(model.tMax - model.tMin) : "";
    $("status").textContent = model.records.length
        ? `${model.sources.map(s => s.name).join(", ")}: ${model.records.length} records, ${span}` +
          ` | shown ${state.filtered.length}` + (r ? ` | selected #${r._i + 1}` : "")
        : "No log loaded.";
}

////////////////////////////////////////////////////////////////////////////////
// Loading

function resetData() {
    stopFollow();
    model.clear();
    clearFrameCache();
    filter.tRange = null;
    state.selected = -1;
    state.analysis = null;
    state.analysisKey = null;
    state.analysisState = { fields: {}, streams: {}, module: null };
    state.dataVersion++;
}

async function loadLocalFiles(files) {
    if (state.loading || !files.length) {
        return;
    }
    state.loading = true;
    resetData();
    state.session = null;
    history.replaceState(null, "", location.pathname);
    try {
        const sorted = [...files].sort((a, b) => a.name.localeCompare(b.name));
        const total = sorted.reduce((sum, file) => sum + file.size, 0);
        let done = 0;
        for (const file of sorted) {
            const source = model.addSource({ name: file.name, size: file.size });
            await readStream(file.stream(), model, source, loaded => setProgress(`Loading ${file.name} ${Math.round(((done + loaded) / total) * 100)} %`));
            done += file.size;
        }
    } catch (e) {
        alert(`Loading failed: ${e.message}`);
    } finally {
        state.loading = false;
        setProgress(null);
        onDataLoaded();
        renderLogFiles();
    }
}

async function fetchLogPart(source, onProgress) {
    const params = new URLSearchParams({ dir: source.dir, name: source.name, offset: source.offset ?? 0 });
    const response = await fetch(`/api/log?${params}`);
    if (!response.ok) {
        throw new Error(`${source.name}: ${response.status} ${response.statusText}`);
    }
    const size = Number(response.headers.get("X-File-Size"));
    const consumed = await readStream(response.body, model, source, onProgress);
    source.offset = (source.offset ?? 0) + consumed;
    source.size = size;
    return consumed;
}

async function loadSession(session) {
    if (state.loading) {
        return;
    }
    state.loading = true;
    resetData();
    state.session = session;
    history.replaceState(null, "", `#log=${session.dir}/${encodeURIComponent(session.name)}`);
    try {
        const total = session.parts.reduce((sum, part) => sum + part.size, 0) || 1;
        let done = 0;
        for (const part of session.parts) {
            const source = model.addSource({ name: part.name, dir: session.dir, server: true, offset: 0 });
            await fetchLogPart(source, loaded => setProgress(`Loading ${part.name} ${Math.round(((done + loaded) / total) * 100)} %`));
            done += part.size;
        }
    } catch (e) {
        alert(`Loading failed: ${e.message}`);
    } finally {
        state.loading = false;
        setProgress(null);
        onDataLoaded();
        renderLogFiles();
        if ($("follow").checked) {
            // the new records come at the end
            startFollow();
            list.scrollToEnd();
        }
    }
}

// files of the log folders grouped into the sessions (the parts of the same
// session: debug_YYYYMMDD_HHMMSS.jsonl, debug_YYYYMMDD_HHMMSS_2.jsonl, ...)
function getSessions(dir) {
    const sessions = new Map();
    for (const file of dir.files) {
        const m = /^(debug_\d{8}_\d{6})(?:_(\d+))?\.jsonl$/.exec(file.name);
        const name = m ? m[1] : file.name.replace(/\.jsonl$/, "");
        const part = m && m[2] ? Number(m[2]) : 1;
        let session = sessions.get(name);
        if (!session) {
            session = { dir: dir.index, name, parts: [], size: 0, mtime: 0 };
            sessions.set(name, session);
        }
        session.parts.push({ ...file, part });
        session.size += file.size;
        session.mtime = Math.max(session.mtime, file.mtime);
    }
    for (const session of sessions.values()) {
        session.parts.sort((a, b) => a.part - b.part);
    }
    return [...sessions.values()].sort((a, b) => b.name.localeCompare(a.name));
}

function formatSessionName(name) {
    const m = /^debug_(\d{4})(\d{2})(\d{2})_(\d{2})(\d{2})(\d{2})$/.exec(name);
    return m ? `${m[1]}-${m[2]}-${m[3]} ${m[4]}:${m[5]}:${m[6]}` : name;
}

async function refreshLogFiles() {
    try {
        const response = await fetch("/api/logs");
        if (!response.ok) {
            throw new Error(response.statusText);
        }
        const { dirs } = await response.json();
        state.server = true;
        state.serverDirs = dirs;
    } catch {
        state.server = false;
        state.serverDirs = [];
    }
    renderLogFiles();
}

function renderLogFiles() {
    const container = $("log-files");
    container.replaceChildren();
    if (!state.server) {
        container.append(el("div", { class: "note" }, "Not served by server.mjs: open the files or drop them here."));
        return;
    }
    for (const dir of state.serverDirs) {
        if (!dir.exists) {
            continue;
        }
        const sessions = getSessions(dir);
        container.append(el("div", { class: "log-dir", title: dir.path }, dir.path));
        if (!sessions.length) {
            container.append(el("div", { class: "note" }, "No debug logs."));
        }
        for (const session of sessions) {
            const active = state.session && state.session.dir === session.dir && state.session.name === session.name;
            container.append(el("div", {
                class: `log-session${active ? " active" : ""}`,
                title: session.parts.map(part => `${part.name} ${formatSize(part.size)}`).join("\n"),
                onclick: () => loadSession(session)
            },
            el("span", {}, formatSessionName(session.name)),
            el("span", { class: "log-size" }, `${session.parts.length > 1 ? `${session.parts.length} parts, ` : ""}${formatSize(session.size)}`)));
        }
    }
    if (!state.serverDirs.some(dir => dir.exists)) {
        container.append(el("div", { class: "note" }, `No Debug folder found: ${state.serverDirs.map(dir => dir.path).join(", ")}. Start the server with --dir.`));
    }
}

////////////////////////////////////////////////////////////////////////////////
// Following the log file (being written by BB3+)

// followTick reads the new records of the loaded session's last file
function startFollow() {
    state.follow = true;
}

function stopFollow() {
    state.follow = false;
    setNewRecords(0);
}

// The list stays at the end while the records are followed, if it is
// scrolled up (to look at the older records) the button shows the number of
// the new records and goes to the end.
function setNewRecords(count) {
    state.newRecords = count;
    const button = $("new-records");
    button.hidden = count === 0;
    button.textContent = `↓ ${count} new`;
}

async function followTick() {
    if (!state.follow || state.followBusy || state.loading || !state.session) {
        return;
    }
    state.followBusy = true;
    try {
        const source = model.sources[model.sources.length - 1];
        const from = model.records.length;
        let consumed = await fetchLogPart(source);
        if (consumed === 0) {
            // the next part of the session
            const response = await fetch("/api/logs");
            const { dirs } = await response.json();
            const dir = dirs.find(d => d.index === state.session.dir);
            const session = dir && getSessions(dir).find(s => s.name === state.session.name);
            const nextPart = session?.parts.find(part => part.part === (session.parts.find(p => p.name === source.name)?.part ?? 0) + 1);
            if (nextPart) {
                const nextSource = model.addSource({ name: nextPart.name, dir: state.session.dir, server: true, offset: 0 });
                consumed = await fetchLogPart(nextSource);
                state.session = session;
            }
        }
        if (model.records.length > from) {
            onRecordsAppended(from);
        }
    } catch (e) {
        console.error(e);
    } finally {
        state.followBusy = false;
    }
}

////////////////////////////////////////////////////////////////////////////////
// Filters

function onDataLoaded() {
    state.dataVersion++;
    renderFilters();
    refilter({ keepSelection: false });
    $("list").focus();
    if (state.view === "analysis") {
        renderAnalysis();
    }
}

function onRecordsAppended(from) {
    const atEnd = list.isScrolledToEnd();
    state.dataVersion++;
    let predicate;
    try {
        predicate = filter.compile();
    } catch {
        predicate = () => true;
    }
    const added = applyFilter(model.records, predicate, from);
    for (const index of added) {
        state.filtered.push(index);
    }
    list.setCount(state.filtered.length);
    if (atEnd) {
        list.scrollToEnd();
    } else if (added.length) {
        setNewRecords(state.newRecords + added.length);
    }
    updateOverview();
    renderFilterCounts();
    updateStatus();
}

const FILTER_GROUPS = [
    { key: "sev", title: "Severity", order: values => SEVERITIES.filter(v => values.includes(v)) },
    { key: "cat", title: "Category", order: values => values.sort() },
    { key: "slot", title: "Slot", order: values => values.sort(), label: v => (v === "-" ? "none" : `slot ${v}`) },
    { key: "type", title: "Module record type", order: values => values.sort(), label: v => (v === "-" ? "none" : v) },
    { key: "dir", title: "Direction", order: values => values.sort(), label: v => (v === "-" ? "none" : v) }
];

function renderFilters() {
    const container = $("filter-groups");
    container.replaceChildren();
    for (const group of FILTER_GROUPS) {
        const counts = model.counts[group.key];
        const values = group.order([...counts.keys()]);
        if (!values.length) {
            continue;
        }
        const setAll = visible => {
            if (visible) {
                filter.hidden[group.key].clear();
            } else {
                for (const value of values) {
                    filter.hidden[group.key].add(value);
                }
            }
            renderFilters();
            refilter();
        };
        const box = el("div", { class: "filter-group" },
            el("div", { class: "filter-title" }, group.title,
                el("span", { class: "spacer" }),
                el("button", { class: "link", onclick: () => setAll(true) }, "all"),
                el("button", { class: "link", onclick: () => setAll(false) }, "none")));
        for (const value of values) {
            const checkbox = el("input", { type: "checkbox", checked: !filter.isHidden(group.key, value) });
            const label = el("label", {
                class: `filter-item${group.key === "sev" ? ` sev-${value}` : ""}`,
                title: "Alt+click: only this",
                onclick: event => {
                    if (event.altKey) {
                        event.preventDefault();
                        filter.hidden[group.key] = new Set(values.filter(v => v !== value));
                        renderFilters();
                        refilter();
                    }
                }
            }, checkbox, el("span", {}, group.label ? group.label(value) : value), el("span", { class: "count", dataset: { key: group.key, value } }, counts.get(value)));
            checkbox.addEventListener("change", () => {
                if (checkbox.checked) {
                    filter.hidden[group.key].delete(value);
                } else {
                    filter.hidden[group.key].add(value);
                }
                refilter();
            });
            box.append(label);
        }
        container.append(box);
    }

    // field names for the field filter
    const names = new Set(model.fieldNames);
    for (const meta of model.modules) {
        for (const field of meta.moduleFields) {
            if (field) {
                names.add(field.name);
            }
        }
    }
    for (const name of Object.keys(P.TAG)) {
        names.add(name);
    }
    $("field-names").replaceChildren(...[...names].sort().map(name => el("option", { value: name })));
}

function renderFilterCounts() {
    const groups = new Set(FILTER_GROUPS.map(g => g.key));
    let missing = false;
    for (const element of $("filter-groups").querySelectorAll(".count")) {
        element.textContent = model.counts[element.dataset.key].get(element.dataset.value) ?? 0;
    }
    for (const key of groups) {
        const shown = $("filter-groups").querySelectorAll(`.count[data-key="${key}"]`).length;
        if (shown !== model.counts[key].size) {
            missing = true;
        }
    }
    if (missing) {
        renderFilters();
    }
}

function refilter({ keepSelection = true } = {}) {
    let predicate;
    const searchInput = $("search");
    try {
        predicate = filter.compile();
        searchInput.classList.remove("invalid");
    } catch {
        searchInput.classList.add("invalid");
        return;
    }
    state.filtered = applyFilter(model.records, predicate);
    list.setCount(state.filtered.length);

    if (keepSelection && state.selected >= 0) {
        const pos = findPosition(state.selected);
        list.setSelected(state.filtered[pos] === state.selected ? pos : -1);
        list.scrollToIndex(Math.min(pos, state.filtered.length - 1), "center");
    } else {
        list.setSelected(-1);
        list.viewport.scrollTop = 0;
        list.render();
        if (!keepSelection) {
            showDetail();
        }
    }

    $("range").hidden = !filter.tRange;
    if (filter.tRange) {
        $("range-text").textContent = `${formatT(filter.tRange[0])} – ${formatT(filter.tRange[1])}`;
    }
    overview.setRange(filter.tRange);
    updateOverview();
    updateStatus();
    if (state.view === "analysis" && state.analysisTab !== "modules") {
        renderAnalysis();
    }
}

// position in the filtered list of the record or of the first one after it
function findPosition(recordIndex) {
    let lo = 0;
    let hi = state.filtered.length;
    while (lo < hi) {
        const mid = (lo + hi) >> 1;
        if (state.filtered[mid] < recordIndex) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

// time of the record nearest to t on the axis of all the files
function formatT(t) {
    const records = model.records;
    let lo = 0;
    let hi = records.length - 1;
    while (lo < hi) {
        const mid = (lo + hi) >> 1;
        if (records[mid]._t < t) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    let r = records[lo];
    if (lo > 0 && (!r || t - records[lo - 1]._t < r._t - t)) {
        r = records[lo - 1];
    }
    if (!r) {
        return "";
    }
    const time = r.time?.slice(11) ?? "";
    const offset = (t - r._t) / 1000;
    return Math.abs(offset) < 1 ? time : `${time} ${offset > 0 ? "+" : ""}${P.formatNumber(offset, 4)} ms`;
}

function setupFilterInputs() {
    let searchTimer = 0;
    $("search").addEventListener("input", () => {
        clearTimeout(searchTimer);
        searchTimer = setTimeout(() => {
            filter.text = $("search").value;
            refilter();
        }, 250);
    });
    $("regex").addEventListener("change", () => {
        filter.regex = $("regex").checked;
        refilter();
    });
    let fieldTimer = 0;
    $("field").addEventListener("input", () => {
        clearTimeout(fieldTimer);
        fieldTimer = setTimeout(() => {
            filter.field = $("field").value;
            refilter();
        }, 250);
    });
    const levelSelect = $("level");
    levelSelect.replaceChildren(...LEVEL_NAMES.map((name, level) => el("option", { value: level, selected: level === filter.maxLevel }, `≤ ${level} ${name}`)));
    levelSelect.addEventListener("change", () => {
        filter.maxLevel = Number(levelSelect.value);
        refilter();
    });
    $("range-clear").addEventListener("click", () => {
        filter.tRange = null;
        refilter();
    });
    $("clear-filters").addEventListener("click", () => {
        const fresh = new Filter();
        Object.assign(filter, fresh);
        $("search").value = "";
        $("regex").checked = false;
        $("field").value = "";
        levelSelect.value = String(filter.maxLevel);
        renderFilters();
        refilter();
    });
}

////////////////////////////////////////////////////////////////////////////////
// List, overview and details

const list = new VirtualList($("list"), {
    rowHeight: ROW_HEIGHT,
    createRow: () => el("div", { class: "row" },
        el("span", { class: "c-time" }), el("span", { class: "c-delta" }), el("span", { class: "c-level" }),
        el("span", { class: "c-sev" }), el("span", { class: "c-cat" }), el("span", { class: "c-slot" }),
        el("span", { class: "c-type" }), el("span", { class: "c-summary" })),
    renderRow: (row, pos, selected) => {
        const r = model.records[state.filtered[pos]];
        const prev = pos > 0 ? model.records[state.filtered[pos - 1]] : null;
        const sev = getSeverity(r);
        row.className = `vl-row row sev-${sev} cat-${r.cat}${r.dir ? ` dir-${r.dir}` : ""}${selected ? " selected" : ""}`;
        const cells = row.children;
        cells[0].textContent = r.time ? r.time.slice(11) : "";
        cells[1].textContent = prev && r._t >= prev._t ? `+${((r._t - prev._t) / 1000).toFixed(3)}` : "";
        cells[2].textContent = r.level;
        cells[3].textContent = sev === "debug" ? "" : sev;
        cells[4].textContent = r.cat;
        cells[5].textContent = r.slot ?? "";
        cells[6].textContent = r.type ? `${r.type}${r.dir ? ` ${r.dir}` : ""}` : (r.src ?? "");
        cells[7].textContent = getSummary(r);
    },
    onActivate: pos => {
        selectPosition(pos);
        $("list").focus();
    }
});

$("list").addEventListener("scroll", () => {
    updateOverviewView();
    if (state.newRecords && list.isScrolledToEnd()) {
        setNewRecords(0);
    }
});

$("new-records").addEventListener("click", () => {
    list.scrollToEnd();
    setNewRecords(0);
    $("list").focus();
});

const overview = new Overview($("overview"), {
    formatTime: formatT,
    onJump: t => {
        let lo = 0;
        let hi = state.filtered.length;
        while (lo < hi) {
            const mid = (lo + hi) >> 1;
            if (model.records[state.filtered[mid]]._t < t) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        list.scrollToIndex(Math.min(lo, state.filtered.length - 1), "top");
        updateOverviewView();
    },
    onRange: range => {
        filter.tRange = range;
        refilter();
    }
});

function updateOverview() {
    overview.setData(model.records, state.filtered, model.tMin, model.tMax);
    updateOverviewView();
}

function updateOverviewView() {
    if (!state.filtered.length) {
        return;
    }
    const { first, count } = list.getVisibleRange();
    const a = model.records[state.filtered[Math.min(first, state.filtered.length - 1)]];
    const b = model.records[state.filtered[Math.min(first + count, state.filtered.length - 1)]];
    overview.setView(a._t, b._t);
}

function selectPosition(pos) {
    if (pos < 0 || pos >= state.filtered.length) {
        return;
    }
    state.selected = state.filtered[pos];
    list.setSelected(pos);
    list.scrollToIndex(pos, "nearest");
    showDetail();
}

// Selects the record (also if it is not shown with the current filter).
function selectRecord(index, showLog = false) {
    if (showLog) {
        setView("log");
    }
    state.selected = index;
    const pos = findPosition(index);
    if (state.filtered[pos] === index) {
        list.setSelected(pos);
        list.scrollToIndex(pos, "center");
    } else {
        list.setSelected(-1);
        list.scrollToIndex(Math.min(pos, state.filtered.length - 1), "center");
    }
    showDetail();
}

function showDetail() {
    const r = model.records[state.selected];
    const container = $("detail");
    renderDetail(container, r, detailContext);
    if (r && state.filtered[findPosition(r._i)] !== r._i) {
        container.prepend(el("div", { class: "note hidden-note" }, "This record is hidden by the filters."));
    }
    updateStatus();
}

const detailContext = {
    model,
    get scpiErrors() {
        return state.scpiErrors;
    },
    get compareFrames() {
        return state.compareFrames;
    },
    setCompareFrames(value) {
        state.compareFrames = value;
        saveSetting("compareFrames", value);
        showDetail();
    },
    selectRecord,
    showModule(meta) {
        state.analysisState.module = meta;
        state.analysisTab = "modules";
        setView("analysis");
    },
    plotField({ slot, dir, tag, ch }) {
        state.analysisState.fields.seriesKey = `${slot}|${dir}|${P.getFieldKey(tag, ch)}`;
        state.analysisState.fields.valueKey = null;
        state.analysisTab = "fields";
        setView("analysis");
    },
    filterField(name) {
        $("field").value = name;
        filter.field = name;
        setView("log");
        refilter();
    }
};

function setupKeyboard() {
    $("list").addEventListener("keydown", event => {
        const pos = list.selected;
        const page = Math.max(1, list.getVisibleRange().count - 1);
        let next = null;
        switch (event.key) {
            case "ArrowDown": next = pos < 0 ? list.getVisibleRange().first : pos + 1; break;
            case "ArrowUp": next = pos < 0 ? list.getVisibleRange().first : pos - 1; break;
            case "PageDown": next = (pos < 0 ? list.getVisibleRange().first : pos) + page; break;
            case "PageUp": next = (pos < 0 ? list.getVisibleRange().first : pos) - page; break;
            case "Home": next = 0; break;
            case "End": next = state.filtered.length - 1; break;
            default: return;
        }
        event.preventDefault();
        selectPosition(Math.max(0, Math.min(state.filtered.length - 1, next)));
    });
}

function setupSplitter() {
    const splitter = $("splitter");
    const detail = $("detail");
    detail.style.height = `${loadSetting("detailHeight", 300)}px`;
    splitter.addEventListener("mousedown", event => {
        event.preventDefault();
        const startY = event.clientY;
        const startHeight = detail.offsetHeight;
        const onMove = moveEvent => {
            const height = Math.max(60, Math.min(window.innerHeight - 200, startHeight - (moveEvent.clientY - startY)));
            detail.style.height = `${height}px`;
        };
        const onUp = () => {
            window.removeEventListener("mousemove", onMove);
            window.removeEventListener("mouseup", onUp);
            saveSetting("detailHeight", detail.offsetHeight);
        };
        window.addEventListener("mousemove", onMove);
        window.addEventListener("mouseup", onUp);
    });
}

////////////////////////////////////////////////////////////////////////////////
// Views

function setView(view) {
    state.view = view;
    for (const button of document.querySelectorAll("#views button")) {
        button.classList.toggle("active", button.dataset.view === view);
    }
    $("log-view").hidden = view !== "log";
    $("analysis-view").hidden = view !== "analysis";
    if (view === "analysis") {
        renderAnalysis();
    } else {
        list.render();
        overview.draw();
    }
}

async function getAnalysis() {
    const key = `${state.dataVersion}|${filter.tRange ? filter.tRange.join("-") : ""}`;
    if (state.analysisKey === key) {
        return state.analysis;
    }
    if (state.analysisPromise?.key === key) {
        return state.analysisPromise.promise;
    }
    const promise = analyze(model, filter.tRange, fraction => setProgress(`Analyzing ${Math.round(fraction * 100)} %`))
        .then(analysis => {
            setProgress(null);
            if (state.analysisPromise?.key === key) {
                state.analysis = analysis;
                state.analysisKey = key;
                state.analysisPromise = null;
            }
            return analysis;
        });
    state.analysisPromise = { key, promise };
    return promise;
}

async function renderAnalysis() {
    for (const button of document.querySelectorAll("#analysis-tabs button")) {
        button.classList.toggle("active", button.dataset.tab === state.analysisTab);
    }
    const container = $("analysis-content");
    const ctx = { ...detailContext, selectRecord };
    $("analysis-range").textContent = filter.tRange
        ? `Records in the time range ${formatT(filter.tRange[0])} – ${formatT(filter.tRange[1])}.`
        : "All the records (select a time range in the overview of the log view to analyze only a part).";

    if (state.analysisTab === "modules") {
        renderModules(container, model, state.analysisState.module, ctx);
        return;
    }

    const tab = state.analysisTab;
    container.replaceChildren(el("div", { class: "empty" }, "Analyzing…"));
    const analysis = await getAnalysis();
    if (state.view !== "analysis" || state.analysisTab !== tab) {
        return;
    }
    if (tab === "frames") {
        renderFrames(container, analysis, ctx);
    } else if (tab === "fields") {
        renderFields(container, analysis, ctx, state.analysisState.fields);
    } else if (tab === "streams") {
        renderStreams(container, analysis, ctx, state.analysisState.streams);
    } else if (tab === "scpi") {
        renderScpi(container, analysis, ctx);
    }
}

function setupViews() {
    for (const button of document.querySelectorAll("#views button")) {
        button.addEventListener("click", () => setView(button.dataset.view));
    }
    for (const button of document.querySelectorAll("#analysis-tabs button")) {
        button.addEventListener("click", () => {
            state.analysisTab = button.dataset.tab;
            renderAnalysis();
        });
    }
}

////////////////////////////////////////////////////////////////////////////////
// Files

function setupFiles() {
    $("file-input").addEventListener("change", event => {
        loadLocalFiles(event.target.files);
        event.target.value = "";
    });

    const overlay = $("drop-overlay");
    let dragDepth = 0;
    window.addEventListener("dragenter", event => {
        if (event.dataTransfer?.types.includes("Files")) {
            dragDepth++;
            overlay.hidden = false;
        }
    });
    window.addEventListener("dragleave", () => {
        dragDepth = Math.max(0, dragDepth - 1);
        if (!dragDepth) {
            overlay.hidden = true;
        }
    });
    window.addEventListener("dragover", event => event.preventDefault());
    window.addEventListener("drop", event => {
        event.preventDefault();
        dragDepth = 0;
        overlay.hidden = true;
        loadLocalFiles(event.dataTransfer.files);
    });

    $("refresh-logs").addEventListener("click", refreshLogFiles);

    $("follow").addEventListener("change", () => {
        if ($("follow").checked) {
            startFollow();
            list.scrollToEnd();
        } else {
            stopFollow();
        }
    });
}

////////////////////////////////////////////////////////////////////////////////

async function start() {
    setupFilterInputs();
    setupKeyboard();
    setupSplitter();
    setupViews();
    setupFiles();
    updateStatus();
    showDetail();

    fetch("/api/scpi-errors")
        .then(response => (response.ok ? response.json() : {}))
        .then(errors => {
            state.scpiErrors = errors;
        })
        .catch(() => {});

    await refreshLogFiles();

    // #log=<dir>/<session>: the session from the server
    const m = /^#log=(\d+)\/(.+)$/.exec(location.hash);
    if (m && state.server) {
        const dir = state.serverDirs.find(d => d.index === Number(m[1]));
        const session = dir && getSessions(dir).find(s => s.name === decodeURIComponent(m[2]));
        if (session) {
            await loadSession(session);
        }
    }

    setInterval(followTick, FOLLOW_PERIOD_MS);
    setInterval(() => {
        if (state.server && !document.hidden && !state.loading) {
            refreshLogFiles();
        }
    }, LOG_LIST_PERIOD_MS);
}

start();
