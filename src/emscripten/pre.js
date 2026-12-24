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

// Added before the JavaScript made by Emscripten (--pre-js). Before main() it
// makes the two folders of the simulator, on the main thread (the files are
// reached from the other threads through it):
//
//   /data     the files BB3+ and the modules keep (the settings, the storage,
//             the EEPROM files of the modules). In the browser it is kept in
//             IndexedDB (Module.bb3SaveFiles writes the changes), in node it
//             is the folder Module.bb3DataDir, if given.
//   /modules  the module files (module-*.wasm) listed in modules.json, which
//             are next to this file

if (typeof ENVIRONMENT_IS_PTHREAD == "undefined" || !ENVIRONMENT_IS_PTHREAD) {
    Module["preRun"] = Module["preRun"] || [];

    // The modules of the slots when the simulator is started for the first
    // time (there is no slot_types.txt yet): DCP405+ in the slots 1 and 2 (the
    // second one covers the slot 3) and MIO168+ in the slot 4. Later they are
    // selected on the page.
    var DEFAULT_SLOT_TYPES = "slot1=0x999A\nslot2=0x999A\nslot4=0x9999\n";

    function writeDefaultSlotTypes() {
        var path = "/data/storage/slot_types.txt";
        if (!FS.analyzePath(path).exists) {
            if (!FS.analyzePath("/data/storage").exists) {
                FS.mkdir("/data/storage");
            }
            FS.writeFile(path, DEFAULT_SLOT_TYPES);
        }
    }

    Module["preRun"].push(function () {
        FS.mkdir("/data");

        if (ENVIRONMENT_IS_NODE) {
            if (Module["bb3DataDir"]) {
                FS.mount(NODEFS, { root: Module["bb3DataDir"] }, "/data");
            }
            writeDefaultSlotTypes();
            Module["bb3SaveFiles"] = function (callback) {
                if (callback) {
                    callback();
                }
            };
        } else {
            FS.mount(IDBFS, {}, "/data");

            addRunDependency("bb3-data");
            FS.syncfs(true, function (error) {
                if (error) {
                    err("The saved files are not loaded: " + error);
                }
                writeDefaultSlotTypes();
                removeRunDependency("bb3-data");
            });

            // one save at a time, the next one after it if asked meanwhile
            var saving = false;
            var saveAgain = false;
            var callbacks = [];
            Module["bb3SaveFiles"] = function (callback) {
                if (callback) {
                    callbacks.push(callback);
                }
                if (saving) {
                    saveAgain = true;
                    return;
                }
                saving = true;
                var currentCallbacks = callbacks;
                callbacks = [];
                FS.syncfs(false, function (error) {
                    if (error) {
                        err("The files are not saved: " + error);
                    }
                    saving = false;
                    currentCallbacks.forEach(function (callback) {
                        callback();
                    });
                    if (saveAgain) {
                        saveAgain = false;
                        Module["bb3SaveFiles"]();
                    }
                });
            };
        }
    });

    Module["preRun"].push(function () {
        FS.mkdir("/modules");

        if (ENVIRONMENT_IS_NODE) {
            var fs = require("fs");
            var path = require("path");
            JSON.parse(fs.readFileSync(path.join(__dirname, "modules.json"), "utf8")).forEach(function (item) {
                var fileName = item.file;
                FS.writeFile("/modules/" + fileName, fs.readFileSync(path.join(__dirname, fileName)));
            });
            return;
        }

        function fetchFile(fileName) {
            return fetch(locateFile(fileName)).then(function (response) {
                if (!response.ok) {
                    throw new Error(fileName + ": " + response.status + " " + response.statusText);
                }
                return response;
            });
        }

        addRunDependency("bb3-modules");
        fetchFile("modules.json")
            .then(function (response) {
                return response.json();
            })
            .then(function (modules) {
                return Promise.all(
                    modules.map(function (item) {
                        var fileName = item.file;
                        return fetchFile(fileName)
                            .then(function (response) {
                                return response.arrayBuffer();
                            })
                            .then(function (arrayBuffer) {
                                FS.writeFile("/modules/" + fileName, new Uint8Array(arrayBuffer));
                            });
                    })
                );
            })
            .catch(function (error) {
                err("The modules are not loaded: " + error);
            })
            .then(function () {
                removeRunDependency("bb3-modules");
            });
    });
}
