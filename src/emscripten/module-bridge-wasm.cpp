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

// The modules of the web simulator. It replaces module-bridge-local.cpp (the
// module libraries loaded with dlopen) of the other simulator builds.
//
// A module is a WebAssembly module of its own (module-*.wasm, the same sources
// as the module library of the other simulators, see README.md). The web page
// puts the files in /modules before BB3+ starts. For each slot with a module
// the bridge makes a new instance of its WebAssembly module, so every slot
// has a module with its own memory, like the processor of a real module.
//
// An instance belongs to the thread that made it, so each one has a thread
// that makes all the calls into it (module-host.js), and the frames are
// copied between the memory of BB3+ and the memory of the module.

#include <eez/conf-internal.h>

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <emscripten.h>

#include <bb3/debug_log.h>
#include <bb3/module/module.h>
#include <bb3/module/module-bridge-local.h>
#include <bb3/platform/platform.h>

#include <bb3-module-library.h>

// the folder with the module files, filled by the web page (pre.js)
static const char MODULES_DIR[] = "/modules";

// the module file names: module-<name>.wasm
static const char MODULE_FILE_PREFIX[] = "module-";
static const size_t MODULE_FILE_PREFIX_LENGTH = sizeof(MODULE_FILE_PREFIX) - 1;
static const char MODULE_FILE_EXT[] = ".wasm";

// Same as the USB frames, large enough for the field samples of the data
// logging at 128 kSPS.
#define FRAME_SIZE 4096

static const size_t MAX_NAME_LENGTH = 64;

////////////////////////////////////////////////////////////////////////////////
// module-host.js. The functions that take instanceId are called only from the
// thread that called bb3_module_host_load with that instanceId.

extern "C" {

// Makes an instance of the WebAssembly module in wasm (wasmSize bytes) and
// gets its bb3_module_library_t. In library the pointers are of the module:
// name is not valid here (it is copied to name) and the functions are called
// with bb3_module_host_call_*. Returns 0 if it fails.
int bb3_module_host_load(int instanceId, const uint8_t *wasm, uint32_t wasmSize, const char *libraryName, bb3_module_library_t *library, uint32_t librarySize, char *name, uint32_t nameSize, uint32_t frameSize);
void bb3_module_host_unload(int instanceId);

uint32_t bb3_module_host_call_create_module_context(int instanceId, uint32_t func);
int bb3_module_host_call_transmit(int instanceId, uint32_t func, uint32_t moduleContext, const uint8_t *inData, uint8_t *outData, int dataLength);
void bb3_module_host_call_sync_pulse(int instanceId, uint32_t func, uint32_t moduleContext);

} // extern "C"

////////////////////////////////////////////////////////////////////////////////
// The files of the modules (bb3_sim_eeprom_t), called by module-host.js. They
// are in the modules folder of the data folder, kept by the browser.

static std::string getModuleFilePath(const char *fileName) {
    std::string dir = eez::platform::getDataFolderPath() + "/modules";
    mkdir(dir.c_str(), 0777);
    // only a file name
    const char *name = strrchr(fileName, '/');
    return dir + "/" + (name ? name + 1 : fileName);
}

extern "C" {

// The number of bytes read, -1 if there is no such file
EMSCRIPTEN_KEEPALIVE int bb3_module_host_file_read(const char *fileName, uint8_t *data, uint32_t size) {
    FILE *fp = fopen(getModuleFilePath(fileName).c_str(), "rb");
    if (!fp) {
        return -1;
    }
    size_t n = fread(data, 1, size, fp);
    fclose(fp);
    return (int)n;
}

// 1 if the file is written
EMSCRIPTEN_KEEPALIVE int bb3_module_host_file_write(const char *fileName, const uint8_t *data, uint32_t size) {
    FILE *fp = fopen(getModuleFilePath(fileName).c_str(), "wb");
    if (!fp) {
        return 0;
    }
    bool ok = fwrite(data, 1, size, fp) == size;
    fclose(fp);
    return ok;
}

} // extern "C"

////////////////////////////////////////////////////////////////////////////////
// The module libraries: the module files

struct ModuleFile {
    // library name: the file name without "module-" and the extension
    char libraryName[MAX_NAME_LENGTH];
    uint8_t *wasm;
    uint32_t wasmSize;
    // module_type and name, for the front panel
    bb3_module_library_t library;
    char name[MAX_NAME_LENGTH];
    // the instances made so far
    int numInstances;
};

static ModuleFile g_moduleFiles[MAX_MODULE_LIBRARIES];
static int g_numModuleFiles;

// instanceId of bb3_module_host_load: 0 while a module file is added
static int g_lastInstanceId;

static void addModuleFile(const char *path, const char *libraryName, size_t libraryNameLength) {
    if (g_numModuleFiles == MAX_MODULE_LIBRARIES) {
        eez::debug_log::report("error", "module", -1, "Too many modules");
        return;
    }

    ModuleFile &moduleFile = g_moduleFiles[g_numModuleFiles];

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        eez::debug_log::report("error", "module", -1, "Error opening module file: %s", path);
        return;
    }
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t *wasm = size > 0 ? (uint8_t *)malloc(size) : nullptr;
    bool ok = wasm && fread(wasm, 1, size, fp) == (size_t)size;
    fclose(fp);
    if (!ok) {
        free(wasm);
        eez::debug_log::report("error", "module", -1, "Error reading module file: %s", path);
        return;
    }

    snprintf(moduleFile.libraryName, sizeof(moduleFile.libraryName), "%.*s", (int)libraryNameLength, libraryName);

    // an instance only to get module_type and name
    if (!bb3_module_host_load(0, wasm, (uint32_t)size, moduleFile.libraryName, &moduleFile.library, sizeof(moduleFile.library), moduleFile.name, sizeof(moduleFile.name), FRAME_SIZE)) {
        free(wasm);
        eez::debug_log::report("error", "module", -1, "Error loading module: %s", path);
        return;
    }
    bb3_module_host_unload(0);

    moduleFile.wasm = wasm;
    moduleFile.wasmSize = (uint32_t)size;
    // the functions are called only in the instances
    moduleFile.library.name = moduleFile.name;
    moduleFile.library.create_module_context = nullptr;
    moduleFile.library.destroy_module_context = nullptr;
    moduleFile.library.transmit = nullptr;
    moduleFile.library.sync_pulse = nullptr;

    g_numModuleFiles++;
}

void loadDynamicModuleLibraries() {
    static bool g_loaded = false;
    if (g_loaded) {
        return;
    }
    g_loaded = true;

    // sorted by name: the order of the module types on the front panel
    std::vector<std::string> fileNames;
    DIR *d = opendir(MODULES_DIR);
    if (!d) {
        return;
    }
    struct dirent *entry;
    while ((entry = readdir(d)) != NULL) {
        fileNames.push_back(entry->d_name);
    }
    closedir(d);
    std::sort(fileNames.begin(), fileNames.end());

    for (const std::string &fileNameString : fileNames) {
        const char *fileName = fileNameString.c_str();
        if (strncmp(fileName, MODULE_FILE_PREFIX, MODULE_FILE_PREFIX_LENGTH) != 0) {
            continue;
        }
        const char *libraryName = fileName + MODULE_FILE_PREFIX_LENGTH;
        const char *ext = strrchr(libraryName, '.');
        if (!ext || ext == libraryName || strcmp(ext, MODULE_FILE_EXT) != 0) {
            continue;
        }
        std::string path = std::string(MODULES_DIR) + "/" + fileName;
        addModuleFile(path.c_str(), libraryName, ext - libraryName);
    }
}

int getNumModuleLibraries() {
    return g_numModuleFiles;
}

const bb3_module_library_t *getModuleLibrary(int index) {
    return index >= 0 && index < g_numModuleFiles ? &g_moduleFiles[index].library : nullptr;
}

////////////////////////////////////////////////////////////////////////////////
// A module instance and its thread

struct ModuleInstance {
    int instanceId;
    ModuleFile *moduleFile;
    // The first instance of a module file has the library name of the file,
    // another one (the same module type in another slot) gets "-slot<N>"
    // added, as the copies of the module libraries of the other simulators,
    // so it has its own files (EEPROM) and serial number.
    char libraryName[MAX_NAME_LENGTH];

    std::thread thread;
    std::mutex mutex;
    std::condition_variable changed;

    enum State { STARTING, RUNNING, FAILED };
    State state = STARTING;

    // the call waiting for the thread or made by it
    enum Call { CALL_NONE, CALL_TRANSMIT, CALL_SYNC_PULSE };
    Call call = CALL_NONE;

    // from transmit_start until transmit_poll returns the result
    bool transmitStarted = false;
    bool transmitDone = false;
    int transmitResult = 0;
    int transmitLength = 0;
    uint8_t txBuffer[FRAME_SIZE];
    uint8_t rxBuffer[FRAME_SIZE];

    void threadMain();
};

void ModuleInstance::threadMain() {
    // the pointers of the module: only for bb3_module_host_call_*
    bb3_module_library_t library;
    char name[MAX_NAME_LENGTH];
    uint32_t moduleContext = 0;

    bool ok = bb3_module_host_load(instanceId, moduleFile->wasm, moduleFile->wasmSize, libraryName, &library, sizeof(library), name, sizeof(name), FRAME_SIZE) != 0;
    if (ok) {
        moduleContext = bb3_module_host_call_create_module_context(instanceId, (uint32_t)(uintptr_t)library.create_module_context);
        ok = moduleContext != 0;
    }

    {
        std::lock_guard<std::mutex> lock(mutex);
        state = ok ? RUNNING : FAILED;
    }
    changed.notify_all();

    if (!ok) {
        return;
    }

    while (true) {
        Call currentCall;
        {
            std::unique_lock<std::mutex> lock(mutex);
            changed.wait(lock, [this] { return call != CALL_NONE; });
            currentCall = call;
        }

        int result = 0;
        if (currentCall == CALL_TRANSMIT) {
            // txBuffer and rxBuffer are not used by the other threads until transmitDone
            result = bb3_module_host_call_transmit(instanceId, (uint32_t)(uintptr_t)library.transmit, moduleContext, txBuffer, rxBuffer, transmitLength);
        } else if (library.sync_pulse) {
            bb3_module_host_call_sync_pulse(instanceId, (uint32_t)(uintptr_t)library.sync_pulse, moduleContext);
        }

        {
            std::lock_guard<std::mutex> lock(mutex);
            if (currentCall == CALL_TRANSMIT) {
                transmitResult = result;
                transmitDone = true;
            }
            call = CALL_NONE;
        }
        changed.notify_all();
    }
}

////////////////////////////////////////////////////////////////////////////////
// The bridge

// the instance of each slot, never destroyed
static ModuleInstance *g_slotInstances[eez::NUM_SLOTS];
static std::mutex g_slotInstancesMutex;

// a module type without a module file, e.g. MODULE_TYPE_UNKNOWN, is a module
// without firmware
static bool module_bridge_wasm_is_firmware_installed(uint8_t slotIndex, uint16_t moduleType) {
    (void)slotIndex;

    loadDynamicModuleLibraries();

    for (int i = 0; i < g_numModuleFiles; i++) {
        if (g_moduleFiles[i].library.module_type == moduleType) {
            return true;
        }
    }

    return false;
}

static void *module_bridge_wasm_init(uint8_t slotIndex, uint16_t moduleType) {
    loadDynamicModuleLibraries();

    if (slotIndex >= eez::NUM_SLOTS) {
        return nullptr;
    }

    ModuleInstance *instance;
    {
        std::lock_guard<std::mutex> lock(g_slotInstancesMutex);

        // the slot keeps its instance
        instance = g_slotInstances[slotIndex];
        if (instance) {
            return instance->moduleFile->library.module_type == moduleType ? instance : nullptr;
        }

        ModuleFile *moduleFile = nullptr;
        for (int i = 0; i < g_numModuleFiles; i++) {
            if (g_moduleFiles[i].library.module_type == moduleType) {
                moduleFile = &g_moduleFiles[i];
                break;
            }
        }
        if (!moduleFile) {
            return nullptr;
        }

        instance = new ModuleInstance();
        instance->instanceId = ++g_lastInstanceId;
        instance->moduleFile = moduleFile;
        if (moduleFile->numInstances == 0) {
            snprintf(instance->libraryName, sizeof(instance->libraryName), "%s", moduleFile->libraryName);
        } else {
            snprintf(instance->libraryName, sizeof(instance->libraryName), "%s-slot%d", moduleFile->libraryName, slotIndex + 1);
        }
        moduleFile->numInstances++;

        g_slotInstances[slotIndex] = instance;
    }

    instance->thread = std::thread([instance] { instance->threadMain(); });
    instance->thread.detach();

    std::unique_lock<std::mutex> lock(instance->mutex);
    instance->changed.wait(lock, [instance] { return instance->state != ModuleInstance::STARTING; });
    if (instance->state == ModuleInstance::FAILED) {
        eez::debug_log::report("error", "module", slotIndex, "Error starting module %s", instance->libraryName);
        return nullptr;
    }

    DebugLogInfo(eez::debug_log::LEVEL_BASIC, "module", "module %s started for slot %d", instance->libraryName, slotIndex + 1);
    return instance;
}

static int module_bridge_wasm_transmit_start(void *context, const uint8_t *in_data, int data_length) {
    ModuleInstance *instance = (ModuleInstance *)context;
    if (data_length <= 0 || data_length > FRAME_SIZE) {
        return -1;
    }

    std::unique_lock<std::mutex> lock(instance->mutex);
    if (instance->state != ModuleInstance::RUNNING || instance->transmitStarted) {
        return -1;
    }
    instance->changed.wait(lock, [instance] { return instance->call == ModuleInstance::CALL_NONE; });

    memcpy(instance->txBuffer, in_data, data_length);
    instance->transmitLength = data_length;
    instance->transmitStarted = true;
    instance->transmitDone = false;
    instance->call = ModuleInstance::CALL_TRANSMIT;
    lock.unlock();
    instance->changed.notify_all();
    return 0;
}

static int module_bridge_wasm_transmit_poll(void *context, uint8_t *out_data, int data_length) {
    ModuleInstance *instance = (ModuleInstance *)context;

    std::lock_guard<std::mutex> lock(instance->mutex);
    if (!instance->transmitStarted || data_length <= 0 || data_length > FRAME_SIZE) {
        return -1;
    }
    if (!instance->transmitDone) {
        return 0;
    }
    instance->transmitStarted = false;
    if (instance->transmitResult != 0) {
        return -1;
    }
    memcpy(out_data, instance->rxBuffer, data_length);
    return 1;
}

// returns when the module has handled the pulse
static void module_bridge_wasm_sync_pulse(void *context) {
    ModuleInstance *instance = (ModuleInstance *)context;

    std::unique_lock<std::mutex> lock(instance->mutex);
    if (instance->state != ModuleInstance::RUNNING) {
        return;
    }
    instance->changed.wait(lock, [instance] { return instance->call == ModuleInstance::CALL_NONE; });
    instance->call = ModuleInstance::CALL_SYNC_PULSE;
    instance->changed.notify_all();
    instance->changed.wait(lock, [instance] { return instance->call != ModuleInstance::CALL_SYNC_PULSE; });
}

ModuleBridge g_moduleBridgeLocal = {
    FRAME_SIZE,
    false,
    module_bridge_wasm_is_firmware_installed,
    module_bridge_wasm_init,
    module_bridge_wasm_transmit_start,
    module_bridge_wasm_transmit_poll,
    nullptr,
    nullptr,
    module_bridge_wasm_sync_pulse
};
