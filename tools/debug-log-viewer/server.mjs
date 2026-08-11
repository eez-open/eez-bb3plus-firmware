#!/usr/bin/env node

// BB3+ debug log viewer server: serves the viewer (public/) and the debug log
// files (*.jsonl) from the Debug folders, so the browser doesn't need access
// to the local files. Node.js only, no packages.
//
//   node server.mjs [--dir <Debug folder>]... [--port 8080] [--host 127.0.0.1]
//
// Without --dir the default Debug folders of BB3+ and its simulator are used
// (see DEFAULT_DIRS). --host 0.0.0.0 makes the viewer available on the
// network, e.g. run the server on BB3+ and open the viewer on the PC.
//
// API:
//   GET /api/logs
//       {"dirs": [{"index": 0, "path": "...", "exists": true,
//                  "files": [{"name": "debug_...jsonl", "size": 123, "mtime": 1700000000000}]}]}
//   GET /api/log?dir=<index>&name=<file name>&offset=<bytes>
//       file content from offset to the current end of the file (the file
//       can still be written by BB3+), X-File-Size header is the file size
//   GET /api/scpi-errors
//       {"<code>": "<text>"}, from the firmware sources (libscpi and BB3+
//       errors), empty if they are not found

import fs from "node:fs";
import fsp from "node:fs/promises";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";

const TOOL_DIR = path.dirname(fileURLToPath(import.meta.url));
const PUBLIC_DIR = path.join(TOOL_DIR, "public");

// SCPI error lists (X(name, code, "text") macros) in the firmware sources
const SCPI_ERROR_FILES = [
    "../../src/eez-framework/src/eez/libs/libscpi/inc/scpi/error.h",
    "../../src/bb3/scpi/scpi_user_config.h"
].map(file => path.join(TOOL_DIR, file));

// BB3+ (CM5) and the simulator, see getConfFilePath in eez-framework
const DEFAULT_DIRS = [
    ".bb3_plus/sd_card/Debug",
    ".bb3_plus_sim_64bit/sd_card/Debug",
    ".bb3_plus_sim/sd_card/Debug"
].map(dir => path.join(os.homedir(), dir));

const CONTENT_TYPES = {
    ".html": "text/html; charset=utf-8",
    ".js": "text/javascript; charset=utf-8",
    ".mjs": "text/javascript; charset=utf-8",
    ".css": "text/css; charset=utf-8",
    ".json": "application/json; charset=utf-8",
    ".svg": "image/svg+xml",
    ".png": "image/png",
    ".ico": "image/x-icon"
};

const { values: options } = parseArgs({
    options: {
        dir: { type: "string", short: "d", multiple: true },
        port: { type: "string", short: "p", default: "8080" },
        host: { type: "string", default: "127.0.0.1" },
        help: { type: "boolean", short: "h" }
    }
});

if (options.help) {
    console.log(`Usage: node server.mjs [--dir <Debug folder>]... [--port 8080] [--host 127.0.0.1]

Default folders:
${DEFAULT_DIRS.map(dir => `  ${dir}`).join("\n")}`);
    process.exit(0);
}

const logDirs = (options.dir?.length ? options.dir : DEFAULT_DIRS).map(dir => path.resolve(dir));

////////////////////////////////////////////////////////////////////////////////

function sendJson(res, status, value) {
    const body = JSON.stringify(value);
    res.writeHead(status, {
        "Content-Type": "application/json; charset=utf-8",
        "Content-Length": Buffer.byteLength(body),
        "Cache-Control": "no-store"
    });
    res.end(body);
}

function sendError(res, status, message) {
    sendJson(res, status, { error: message });
}

async function listLogs() {
    const dirs = [];
    for (let index = 0; index < logDirs.length; index++) {
        const dirPath = logDirs[index];
        const dir = { index, path: dirPath, exists: false, files: [] };
        try {
            const entries = await fsp.readdir(dirPath, { withFileTypes: true });
            dir.exists = true;
            for (const entry of entries) {
                if (entry.isFile() && entry.name.endsWith(".jsonl")) {
                    const stat = await fsp.stat(path.join(dirPath, entry.name));
                    dir.files.push({ name: entry.name, size: stat.size, mtime: stat.mtimeMs });
                }
            }
            dir.files.sort((a, b) => a.name.localeCompare(b.name));
        } catch (e) {
            if (e.code !== "ENOENT") {
                dir.error = e.message;
            }
        }
        dirs.push(dir);
    }
    return { dirs };
}

let scpiErrors = null;

async function getScpiErrors() {
    if (!scpiErrors) {
        scpiErrors = {};
        for (const file of SCPI_ERROR_FILES) {
            try {
                const text = await fsp.readFile(file, "utf8");
                for (const m of text.matchAll(/X\(\s*\w+\s*,\s*(-?\d+)\s*,\s*"([^"]*)"\s*\)/g)) {
                    scpiErrors[m[1]] = m[2];
                }
            } catch {
                // not in the firmware repository
            }
        }
    }
    return scpiErrors;
}

// Path of the log file from the request parameters, null if they are not
// valid (only the *.jsonl files directly in the log folders).
function getLogFilePath(params) {
    const dirIndex = Number(params.get("dir"));
    const name = params.get("name") ?? "";
    if (!Number.isInteger(dirIndex) || dirIndex < 0 || dirIndex >= logDirs.length) {
        return null;
    }
    if (!name.endsWith(".jsonl") || name !== path.basename(name) || name.includes("\0")) {
        return null;
    }
    return path.join(logDirs[dirIndex], name);
}

async function sendLog(res, params) {
    const filePath = getLogFilePath(params);
    if (!filePath) {
        sendError(res, 400, "invalid log file");
        return;
    }

    let stat;
    try {
        stat = await fsp.stat(filePath);
    } catch {
        sendError(res, 404, "log file not found");
        return;
    }

    const size = stat.size;
    const offset = Math.min(Math.max(Number(params.get("offset")) || 0, 0), size);

    res.writeHead(200, {
        "Content-Type": "application/x-ndjson; charset=utf-8",
        "Content-Length": size - offset,
        "X-File-Size": size,
        "Cache-Control": "no-store"
    });

    if (offset === size) {
        res.end();
        return;
    }

    // up to the size at the stat, the file can grow meanwhile
    const stream = fs.createReadStream(filePath, { start: offset, end: size - 1 });
    stream.on("error", () => res.destroy());
    stream.pipe(res);
}

async function sendStatic(res, urlPath) {
    let relativePath;
    try {
        relativePath = decodeURIComponent(urlPath);
    } catch {
        sendError(res, 400, "invalid path");
        return;
    }
    if (relativePath.endsWith("/")) {
        relativePath += "index.html";
    }

    const filePath = path.join(PUBLIC_DIR, relativePath);
    if (!filePath.startsWith(PUBLIC_DIR + path.sep)) {
        sendError(res, 403, "forbidden");
        return;
    }

    try {
        const data = await fsp.readFile(filePath);
        res.writeHead(200, {
            "Content-Type": CONTENT_TYPES[path.extname(filePath)] ?? "application/octet-stream",
            "Content-Length": data.length,
            "Cache-Control": "no-cache"
        });
        res.end(data);
    } catch {
        sendError(res, 404, "not found");
    }
}

const server = http.createServer(async (req, res) => {
    try {
        const url = new URL(req.url, "http://localhost");
        if (req.method !== "GET" && req.method !== "HEAD") {
            sendError(res, 405, "method not allowed");
        } else if (url.pathname === "/api/logs") {
            sendJson(res, 200, await listLogs());
        } else if (url.pathname === "/api/log") {
            await sendLog(res, url.searchParams);
        } else if (url.pathname === "/api/scpi-errors") {
            sendJson(res, 200, await getScpiErrors());
        } else {
            await sendStatic(res, url.pathname);
        }
    } catch (e) {
        if (!res.headersSent) {
            sendError(res, 500, e.message);
        } else {
            res.destroy();
        }
    }
});

server.on("error", e => {
    console.error(`Debug log viewer: ${e.message}`);
    process.exit(1);
});

server.listen(Number(options.port), options.host, () => {
    const host = options.host === "0.0.0.0" || options.host === "::" ? os.hostname() : options.host;
    console.log(`Debug log viewer: http://${host}:${options.port}/`);
    // all the folders are checked again at each request, a Debug folder
    // created later is also listed
    const existingDirs = logDirs.filter(dir => fs.existsSync(dir));
    if (existingDirs.length) {
        for (const dir of existingDirs) {
            console.log(`  ${dir}`);
        }
    } else {
        console.log(`  No Debug folder yet, checked:\n${logDirs.map(dir => `    ${dir}`).join("\n")}`);
    }
});
