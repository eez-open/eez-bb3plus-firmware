#!/usr/bin/env node
/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

// Makes and serves an apt repository of the BB3+ packages: static files, with
// several versions of a package and the suites testing and stable. See
// packaging/README.md.
//
//     node packaging/repo.mjs add [--suite testing] FILE.deb ...
//     node packaging/repo.mjs promote VERSION
//     node packaging/repo.mjs list
//     node packaging/repo.mjs serve [--port 8000] [--host 127.0.0.1]
//
// --repo FOLDER: the repository (default packaging/out/repo)
// --key FOLDER: private.asc and public.asc, the key that signs it. A test key is
//     made if there is none (default packaging/out/repo-key).

import { spawnSync } from "node:child_process";
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { parseArgs } from "node:util";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const IMAGE = "bb3-plus-packaging";

export const SUITES = ["testing", "stable"];
export const KEY_FILE = "bb3-plus-archive-keyring.asc";

function run(command, args, options = {}) {
    const result = spawnSync(command, args, { maxBuffer: 64 * 1024 * 1024, ...options });
    if (result.error) {
        throw result.error;
    }
    if (result.status !== 0) {
        throw new Error(`${command} ${args[0]} failed\n${result.stderr ?? ""}`);
    }
    return result.stdout?.toString() ?? "";
}

// The file names of the packages of a suite.
function suiteFile(repo, suite) {
    return path.join(repo, "suites", `${suite}.list`);
}

function readSuite(repo, suite) {
    const file = suiteFile(repo, suite);
    return fs.existsSync(file) ? fs.readFileSync(file, "utf8").split("\n").filter(Boolean) : [];
}

function writeSuite(repo, suite, names) {
    fs.mkdirSync(path.join(repo, "suites"), { recursive: true });
    fs.writeFileSync(suiteFile(repo, suite), [...new Set(names)].sort().join("\n") + "\n");
}

// Writes dists/ from pool/ and the lists of the suites, and signs it.
function index(repo, key) {
    const script = `
set -e
export GNUPGHOME=$(mktemp -d)
if [ ! -f /key/private.asc ]; then
    gpg -q --batch --passphrase '' --quick-generate-key 'BB3+ test repository' ed25519 sign never
    gpg -q --batch --armor --export-secret-keys > /key/private.asc
    gpg -q --batch --armor --export > /key/public.asc
fi
gpg -q --batch --import /key/private.asc
cp /key/public.asc /repo/${KEY_FILE}
cd /repo
rm -rf dists
for suite in ${SUITES.join(" ")}; do
    [ -f suites/$suite.list ] || continue
    d=dists/$suite/main/binary-arm64
    mkdir -p $d
    while read -r name; do
        [ -z "$name" ] || { apt-ftparchive packages "pool/$name"; echo; }
    done < suites/$suite.list > $d/Packages
    gzip -9nk $d/Packages
    apt-ftparchive -o APT::FTPArchive::Release::Origin=BB3+ -o APT::FTPArchive::Release::Label=BB3+ \\
        -o APT::FTPArchive::Release::Suite=$suite -o APT::FTPArchive::Release::Codename=$suite \\
        -o APT::FTPArchive::Release::Architectures=arm64 -o APT::FTPArchive::Release::Components=main \\
        release dists/$suite > /tmp/Release
    mv /tmp/Release dists/$suite/Release
    gpg -q --batch --clearsign -o dists/$suite/InRelease dists/$suite/Release
    gpg -q --batch --armor --detach-sign -o dists/$suite/Release.gpg dists/$suite/Release
done
chmod -R a+rX /repo
# on Linux the files belong to the user, not to root of the container
[ -z "$OWNER" ] || chown -R "$OWNER" /repo /key
`;
    fs.mkdirSync(key, { recursive: true });
    run("docker", ["build", "-q", "-t", IMAGE, "-f", path.join(HERE, "Dockerfile"), HERE]);
    const owner = typeof process.getuid === "function" ? `${process.getuid()}:${process.getgid()}` : "";
    run("docker", ["run", "--rm", "-e", `OWNER=${owner}`, "-v", `${path.resolve(repo)}:/repo`, "-v", `${path.resolve(key)}:/key`, IMAGE, "bash", "-c", script]);
}

export function add(repo, key, suite, files) {
    if (!SUITES.includes(suite)) {
        throw new Error(`unknown suite ${suite}`);
    }
    fs.mkdirSync(path.join(repo, "pool"), { recursive: true });
    const names = files.map(file => {
        // ~ stays, it is valid in a URL
        const name = path.basename(file);
        fs.copyFileSync(file, path.join(repo, "pool", name));
        return name;
    });
    writeSuite(repo, suite, [...readSuite(repo, suite), ...names]);
    index(repo, key);
}

// The packages of the version in testing go to stable too.
export function promote(repo, key, version) {
    const names = readSuite(repo, "testing").filter(name => name.split("_")[1] === version);
    if (names.length === 0) {
        throw new Error(`no packages of the version ${version} in testing`);
    }
    writeSuite(repo, "stable", [...readSuite(repo, "stable"), ...names]);
    index(repo, key);
}

// The content of /etc/apt/sources.list.d/bb3-plus.sources
export function sourceFile(url, suite, keyFile = `/usr/share/keyrings/${KEY_FILE}`) {
    return `Types: deb\nURIs: ${url}\nSuites: ${suite}\nComponents: main\nArchitectures: arm64\nSigned-By: ${keyFile}\n`;
}

// Serves the repository, for tests. GitHub Pages does it for the users.
export function serve(repo, port, host = "127.0.0.1", onRequest = () => {}) {
    const root = path.resolve(repo);
    const server = http.createServer((request, response) => {
        const name = decodeURIComponent(new URL(request.url, "http://x").pathname);
        const file = path.resolve(root, "." + name);
        onRequest(name);
        if ((request.method !== "GET" && request.method !== "HEAD") || !file.startsWith(root + path.sep)) {
            response.writeHead(405).end();
            return;
        }
        const stat = fs.statSync(file, { throwIfNoEntry: false });
        if (!stat?.isFile()) {
            response.writeHead(404).end();
            return;
        }
        response.writeHead(200, { "Content-Length": stat.size, "Last-Modified": stat.mtime.toUTCString() });
        if (request.method === "HEAD") {
            response.end();
        } else {
            fs.createReadStream(file).pipe(response);
        }
    });
    return new Promise((resolve, reject) => {
        server.once("error", reject);
        server.listen(port, host, () => resolve(server));
    });
}

async function main() {
    const { values, positionals } = parseArgs({
        allowPositionals: true,
        options: {
            suite: { type: "string", default: "testing" },
            repo: { type: "string", default: path.join(HERE, "out", "repo") },
            key: { type: "string", default: path.join(HERE, "out", "repo-key") },
            port: { type: "string", default: "8000" },
            host: { type: "string", default: "127.0.0.1" },
        },
    });
    const [command, ...args] = positionals;
    if (command === "add" && args.length > 0) {
        add(values.repo, values.key, values.suite, args);
    } else if (command === "promote" && args.length === 1) {
        promote(values.repo, values.key, args[0]);
    } else if (command === "list") {
        for (const suite of SUITES) {
            console.log(`${suite}\n${readSuite(values.repo, suite).map(name => `  ${name}\n`).join("")}`);
        }
    } else if (command === "serve") {
        await serve(values.repo, parseInt(values.port), values.host, name => console.log(name));
        console.log(`http://${values.host}:${values.port}`);
    } else {
        console.error("usage: node packaging/repo.mjs add|promote|list|serve ..., see the beginning of the file");
        process.exitCode = 2;
    }
}

if (import.meta.url === pathToFileURL(process.argv[1]).href) {
    main().catch(err => {
        console.error(err.message);
        process.exitCode = 1;
    });
}
