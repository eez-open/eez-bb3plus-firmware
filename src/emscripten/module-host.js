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

// The host of the modules of the web simulator (Emscripten JS library, see
// module-bridge-wasm.cpp). A module is a WebAssembly module with its own
// memory. It exports bb3_get_module_library, malloc, memory and
// __indirect_function_table, and it imports:
//
//   - "bb3": the functions of bb3-module-sim.c (the EEPROM file, the simulated
//     mainboard)
//   - "wasi_snapshot_preview1": the clock, the output of printf and the
//     environment variables (there are none)
//
// Every thread has its own bb3ModuleHost, an instance is used only by the
// thread that loaded it.

addToLibrary({
    $bb3ModuleHost: {
        // instanceId -> { memory, table, label, inData, outData, leds, boardData }
        instances: {},

        // BB3_SIM_MAX_LEDS
        MAX_LEDS: 8,

        // boardData: the structures of the simulated mainboard are copied through it
        BOARD_DATA_SIZE: 64,

        // the text of the lines not finished yet, by file descriptor
        output: {},

        u8: function (host) {
            return new Uint8Array(host.memory.buffer);
        },

        view: function (host) {
            return new DataView(host.memory.buffer);
        },

        // the zero terminated string at ptr of the memory of the module
        getString: function (host, ptr) {
            var u8 = bb3ModuleHost.u8(host);
            var end = ptr;
            while (u8[end]) {
                end++;
            }
            return new TextDecoder().decode(u8.slice(ptr, end));
        },

        print: function (host, fd, text) {
            var line = (bb3ModuleHost.output[fd] || "") + text;
            var lines = line.split("\n");
            bb3ModuleHost.output[fd] = lines.pop();
            lines.forEach(function (line) {
                (fd == 2 ? err : out)("[module " + host.label + "] " + line);
            });
        },

        // a file of the module: the data are copied through the memory of BB3+
        fileRead: function (host, fileNamePtr, dataPtr, size) {
            var fileName = stringToNewUTF8(bb3ModuleHost.getString(host, fileNamePtr));
            var data = _malloc(size);
            var n = _bb3_module_host_file_read(fileName, data, size);
            if (n > 0) {
                bb3ModuleHost.u8(host).set(HEAPU8.subarray(data, data + n), dataPtr);
            }
            _free(data);
            _free(fileName);
            return n;
        },

        fileWrite: function (host, fileNamePtr, dataPtr, size) {
            var fileName = stringToNewUTF8(bb3ModuleHost.getString(host, fileNamePtr));
            var data = _malloc(size);
            HEAPU8.set(bb3ModuleHost.u8(host).subarray(dataPtr, dataPtr + size), data);
            var ok = _bb3_module_host_file_write(fileName, data, size);
            _free(data);
            _free(fileName);
            return ok;
        },

        getImports: function (host, module) {
            var WASI_ESUCCESS = 0;
            var WASI_EBADF = 8;
            var WASI_ENOSYS = 52;

            var imports = {
                bb3: {
                    // int (const char *file_name, uint8_t *data, uint32_t size):
                    // the number of bytes read, -1 if there is no file
                    file_read: function (fileNamePtr, dataPtr, size) {
                        return bb3ModuleHost.fileRead(host, fileNamePtr, dataPtr, size);
                    },
                    // int (const char *file_name, const uint8_t *data, uint32_t size):
                    // 1 if written
                    file_write: function (fileNamePtr, dataPtr, size) {
                        return bb3ModuleHost.fileWrite(host, fileNamePtr, dataPtr, size);
                    },
                    // bb3_sim_board_t
                    board_set_power_stage: function (slotIndex, stagePtr, size) {
                        HEAPU8.set(bb3ModuleHost.u8(host).subarray(stagePtr, stagePtr + size), host.boardData);
                        _bb3_module_host_board_set_power_stage(slotIndex, host.boardData);
                    },
                    board_get_power_point: function (slotIndex, timeUs, pointPtr, size) {
                        _bb3_module_host_board_get_power_point(slotIndex, timeUs, host.boardData);
                        bb3ModuleHost.u8(host).set(HEAPU8.subarray(host.boardData, host.boardData + size), pointPtr);
                    },
                    board_set_load: function (slotIndex, ohm) {
                        _bb3_module_host_board_set_load(slotIndex, ohm);
                    },
                    board_get_load: function (slotIndex) {
                        return _bb3_module_host_board_get_load(slotIndex);
                    },
                    board_set_dib_fault: function (slotIndex, pullLow) {
                        _bb3_module_host_board_set_dib_fault(slotIndex, pullLow);
                    },
                    board_is_dib_fault_low: function () {
                        return _bb3_module_host_board_is_dib_fault_low();
                    },
                    board_take_dib_fault_edge: function (slotIndex) {
                        return _bb3_module_host_board_take_dib_fault_edge(slotIndex);
                    }
                },

                wasi_snapshot_preview1: {
                    clock_time_get: function (clockId, precision, timePtr) {
                        // 0 is the realtime clock, the others are monotonic. performance.now()
                        // starts with the thread, the modules need the same time.
                        var ms = clockId == 0 ? Date.now() : performance.timeOrigin + performance.now();
                        bb3ModuleHost.view(host).setBigUint64(timePtr, BigInt(Math.round(ms * 1000)) * 1000n, true);
                        return WASI_ESUCCESS;
                    },
                    clock_res_get: function (clockId, resolutionPtr) {
                        bb3ModuleHost.view(host).setBigUint64(resolutionPtr, 1000n, true);
                        return WASI_ESUCCESS;
                    },
                    fd_write: function (fd, iovPtr, iovCount, writtenPtr) {
                        var view = bb3ModuleHost.view(host);
                        var u8 = bb3ModuleHost.u8(host);
                        var written = 0;
                        var text = "";
                        for (var i = 0; i < iovCount; i++) {
                            var ptr = view.getUint32(iovPtr + 8 * i, true);
                            var length = view.getUint32(iovPtr + 8 * i + 4, true);
                            text += new TextDecoder().decode(u8.slice(ptr, ptr + length));
                            written += length;
                        }
                        if (fd == 1 || fd == 2) {
                            bb3ModuleHost.print(host, fd, text);
                        }
                        view.setUint32(writtenPtr, written, true);
                        return WASI_ESUCCESS;
                    },
                    fd_read: function () {
                        return WASI_EBADF;
                    },
                    fd_seek: function () {
                        return WASI_EBADF;
                    },
                    fd_close: function () {
                        return WASI_ESUCCESS;
                    },
                    fd_fdstat_get: function () {
                        return WASI_EBADF;
                    },
                    environ_sizes_get: function (countPtr, sizePtr) {
                        var view = bb3ModuleHost.view(host);
                        view.setUint32(countPtr, 0, true);
                        view.setUint32(sizePtr, 0, true);
                        return WASI_ESUCCESS;
                    },
                    environ_get: function () {
                        return WASI_ESUCCESS;
                    },
                    proc_exit: function (code) {
                        throw new Error("module " + host.label + " exited with code " + code);
                    }
                },

                env: {}
            };

            // anything else the module imports is not available here
            WebAssembly.Module.imports(module).forEach(function (item) {
                if (item.kind != "function") {
                    return;
                }
                if (!imports[item.module]) {
                    imports[item.module] = {};
                }
                if (!imports[item.module][item.name]) {
                    var reported = false;
                    imports[item.module][item.name] = function () {
                        if (!reported) {
                            reported = true;
                            err("[module " + host.label + "] " + item.module + "." + item.name + " is not available in the web simulator");
                        }
                        return item.module == "wasi_snapshot_preview1" ? WASI_ENOSYS : -1;
                    };
                }
            });

            return imports;
        }
    },

    bb3_module_host_load__deps: ["$bb3ModuleHost", "$UTF8ToString", "$stringToUTF8", "$stringToNewUTF8", "malloc", "free", "bb3_module_host_file_read", "bb3_module_host_file_write",
        "bb3_module_host_board_set_power_stage", "bb3_module_host_board_get_power_point", "bb3_module_host_board_set_load", "bb3_module_host_board_get_load",
        "bb3_module_host_board_set_dib_fault", "bb3_module_host_board_is_dib_fault_low", "bb3_module_host_board_take_dib_fault_edge"],
    bb3_module_host_load: function (instanceId, wasm, wasmSize, label, library, librarySize, name, nameSize, frameSize) {
        var host = {
            label: UTF8ToString(label)
        };

        try {
            // a copy: the memory of BB3+ is shared between the threads
            var module = new WebAssembly.Module(HEAPU8.slice(wasm, wasm + wasmSize));
            var instance = new WebAssembly.Instance(module, bb3ModuleHost.getImports(host, module));
            var exports = instance.exports;

            host.memory = exports.memory;
            host.table = exports.__indirect_function_table;

            if (exports._initialize) {
                exports._initialize();
            }

            var libraryPtr = exports.bb3_get_module_library();
            if (!libraryPtr) {
                throw new Error("bb3_get_module_library returned NULL");
            }
            HEAPU8.set(bb3ModuleHost.u8(host).subarray(libraryPtr, libraryPtr + librarySize), library);

            // bb3_module_library_t.name is the second field, after uint16_t module_type
            var namePtr = bb3ModuleHost.view(host).getUint32(libraryPtr + 4, true);
            stringToUTF8(namePtr ? bb3ModuleHost.getString(host, namePtr) : host.label, name, nameSize);

            // the frames of transmit in the memory of the module
            host.inData = exports.malloc(frameSize);
            host.outData = exports.malloc(frameSize);
            // for get_leds
            host.leds = exports.malloc(bb3ModuleHost.MAX_LEDS);
            if (!host.inData || !host.outData || !host.leds) {
                throw new Error("out of memory");
            }
            // in the memory of BB3+
            host.boardData = _malloc(bb3ModuleHost.BOARD_DATA_SIZE);
        } catch (e) {
            err("[module " + host.label + "] " + e);
            return 0;
        }

        bb3ModuleHost.instances[instanceId] = host;
        return 1;
    },

    bb3_module_host_unload__deps: ["$bb3ModuleHost", "free"],
    bb3_module_host_unload: function (instanceId) {
        if (bb3ModuleHost.instances[instanceId]) {
            _free(bb3ModuleHost.instances[instanceId].boardData);
        }
        delete bb3ModuleHost.instances[instanceId];
    },

    bb3_module_host_call_init__deps: ["$bb3ModuleHost"],
    bb3_module_host_call_init: function (instanceId, func, slotIndex) {
        var host = bb3ModuleHost.instances[instanceId];
        try {
            // board is NULL: the module gets it in bb3_sim_instance_init
            return host.table.get(func)(0, slotIndex) ? 1 : 0;
        } catch (e) {
            err("[module " + host.label + "] init: " + e);
            return 0;
        }
    },

    bb3_module_host_call_transmit__deps: ["$bb3ModuleHost"],
    bb3_module_host_call_transmit: function (instanceId, func, inData, outData, dataLength) {
        var host = bb3ModuleHost.instances[instanceId];
        try {
            bb3ModuleHost.u8(host).set(HEAPU8.subarray(inData, inData + dataLength), host.inData);
            var result = host.table.get(func)(host.inData, host.outData, dataLength);
            // after the call: the memory of the module could grow
            HEAPU8.set(bb3ModuleHost.u8(host).subarray(host.outData, host.outData + dataLength), outData);
            return result;
        } catch (e) {
            if (!host.failed) {
                host.failed = true;
                err("[module " + host.label + "] transmit: " + e);
            }
            return -1;
        }
    },

    bb3_module_host_call_sync_pulse__deps: ["$bb3ModuleHost"],
    bb3_module_host_call_sync_pulse: function (instanceId, func) {
        var host = bb3ModuleHost.instances[instanceId];
        try {
            host.table.get(func)();
        } catch (e) {
            err("[module " + host.label + "] sync_pulse: " + e);
        }
    },

    bb3_module_host_call_get_leds__deps: ["$bb3ModuleHost"],
    bb3_module_host_call_get_leds: function (instanceId, func, states, count) {
        var host = bb3ModuleHost.instances[instanceId];
        try {
            bb3ModuleHost.u8(host).fill(0, host.leds, host.leds + bb3ModuleHost.MAX_LEDS);
            host.table.get(func)(host.leds);
            HEAPU8.set(bb3ModuleHost.u8(host).subarray(host.leds, host.leds + count), states);
        } catch (e) {
            HEAPU8.fill(0, states, states + count);
        }
    },

    bb3_module_host_read__deps: ["$bb3ModuleHost"],
    bb3_module_host_read: function (instanceId, ptr, data, size) {
        HEAPU8.set(bb3ModuleHost.u8(bb3ModuleHost.instances[instanceId]).subarray(ptr, ptr + size), data);
    },

    bb3_module_host_read_string__deps: ["$bb3ModuleHost", "$stringToUTF8"],
    bb3_module_host_read_string: function (instanceId, ptr, text, size) {
        stringToUTF8(ptr ? bb3ModuleHost.getString(bb3ModuleHost.instances[instanceId], ptr) : "", text, size);
    }
});
