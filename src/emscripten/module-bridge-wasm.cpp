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
#include <atomic>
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
#include <bb3/platform/simulator/board.h>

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
// with bb3_module_host_call_*. label names the instance in the messages.
// Returns 0 if it fails.
int bb3_module_host_load(int instanceId, const uint8_t *wasm, uint32_t wasmSize, const char *label, bb3_module_library_t *library, uint32_t librarySize, char *name, uint32_t nameSize, uint32_t frameSize);
void bb3_module_host_unload(int instanceId);

// Returns 0 if it fails.
int bb3_module_host_call_init(int instanceId, uint32_t func, int slotIndex);
int bb3_module_host_call_transmit(int instanceId, uint32_t func, const uint8_t *inData, uint8_t *outData, int dataLength);
void bb3_module_host_call_sync_pulse(int instanceId, uint32_t func);
// bb3_sim_front_t.get_leds: count states, 0 if off
void bb3_module_host_call_get_leds(int instanceId, uint32_t func, uint8_t *states, uint32_t count);

// Copies size bytes at ptr of the memory of the module.
void bb3_module_host_read(int instanceId, uint32_t ptr, void *data, uint32_t size);
// The zero terminated string at ptr of the memory of the module, "" if NULL.
void bb3_module_host_read_string(int instanceId, uint32_t ptr, char *text, uint32_t size);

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
// The simulated mainboard (bb3_sim_board_t), called by module-host.js in the threads of
// the modules. The structures are in the memory of BB3+.

extern "C" {

EMSCRIPTEN_KEEPALIVE void bb3_module_host_board_set_power_stage(int slotIndex, const bb3_sim_power_stage_t *stage) {
    eez::simulator::board::get()->set_power_stage(slotIndex, stage);
}

EMSCRIPTEN_KEEPALIVE void bb3_module_host_board_get_power_point(int slotIndex, double timeUs, bb3_sim_power_point_t *point) {
    eez::simulator::board::get()->get_power_point(slotIndex, (uint64_t)timeUs, point);
}

EMSCRIPTEN_KEEPALIVE void bb3_module_host_board_set_load(int slotIndex, float ohm) {
    eez::simulator::board::get()->set_load(slotIndex, ohm);
}

EMSCRIPTEN_KEEPALIVE float bb3_module_host_board_get_load(int slotIndex) {
    return eez::simulator::board::get()->get_load(slotIndex);
}

EMSCRIPTEN_KEEPALIVE void bb3_module_host_board_set_dib_fault(int slotIndex, int pullLow) {
    eez::simulator::board::get()->set_dib_fault(slotIndex, pullLow != 0);
}

EMSCRIPTEN_KEEPALIVE int bb3_module_host_board_is_dib_fault_low() {
    return eez::simulator::board::get()->is_dib_fault_low();
}

EMSCRIPTEN_KEEPALIVE int bb3_module_host_board_take_dib_fault_edge(int slotIndex) {
    return eez::simulator::board::get()->take_dib_fault_edge(slotIndex);
}

} // extern "C"

////////////////////////////////////////////////////////////////////////////////
// The module libraries: the module files

struct ModuleFile {
    uint8_t *wasm;
    uint32_t wasmSize;
    ModuleLibraryInfo info;
};

static ModuleFile g_moduleFiles[MAX_MODULE_LIBRARIES];
static int g_numModuleFiles;

// instanceId of bb3_module_host_load: 0 while a module file is added
static int g_lastInstanceId;

// The front of the module: frontPtr is bb3_module_library_t.front, a pointer of
// the module. The structures are the same in both memories, the pointers in them
// are of the module.
static void readFront(int instanceId, uint32_t frontPtr, ModuleLibraryInfo &info) {
    if (!frontPtr) {
        return;
    }

    bb3_sim_front_t front;
    bb3_module_host_read(instanceId, frontPtr, &front, sizeof(front));

    info.hasFront = true;
    info.width = front.width;
    if (front.mask && front.mask_size > 0) {
        info.mask.resize(front.mask_size);
        bb3_module_host_read(instanceId, (uint32_t)(uintptr_t)front.mask, info.mask.data(), front.mask_size);
    }

    for (int i = 0; i < front.num_leds && i < BB3_SIM_MAX_LEDS; i++) {
        bb3_sim_led_t led;
        bb3_module_host_read(instanceId, (uint32_t)(uintptr_t)(front.leds + i), &led, sizeof(led));
        char name[MAX_NAME_LENGTH];
        bb3_module_host_read_string(instanceId, (uint32_t)(uintptr_t)led.name, name, sizeof(name));

        ModuleLibraryInfo::Led ledInfo;
        ledInfo.name = name;
        ledInfo.x = led.x;
        ledInfo.y = led.y;
        ledInfo.size = led.size;
        for (int j = 0; j < led.num_colors && j < BB3_SIM_LED_MAX_COLORS; j++) {
            ledInfo.colors.push_back(led.colors[j]);
        }
        info.leds.push_back(ledInfo);
    }
}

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

    moduleFile.info.libraryName = std::string(libraryName, libraryNameLength);

    // an instance only to get what the module says about itself
    bb3_module_library_t library;
    char name[MAX_NAME_LENGTH];
    if (!bb3_module_host_load(0, wasm, (uint32_t)size, moduleFile.info.libraryName.c_str(), &library, sizeof(library), name, sizeof(name), FRAME_SIZE)) {
        free(wasm);
        eez::debug_log::report("error", "module", -1, "Error loading module: %s", path);
        return;
    }
    moduleFile.info.moduleType = library.module_type;
    moduleFile.info.name = name;
    readFront(0, (uint32_t)(uintptr_t)library.front, moduleFile.info);
    bb3_module_host_unload(0);

    moduleFile.wasm = wasm;
    moduleFile.wasmSize = (uint32_t)size;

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

const ModuleLibraryInfo *getModuleLibrary(int index) {
    return index >= 0 && index < g_numModuleFiles ? &g_moduleFiles[index].info : nullptr;
}

static ModuleFile *findModuleFile(uint16_t moduleType) {
    for (int i = 0; i < g_numModuleFiles; i++) {
        if (g_moduleFiles[i].info.moduleType == moduleType) {
            return &g_moduleFiles[i];
        }
    }
    return nullptr;
}

const ModuleLibraryInfo *findModuleLibrary(uint16_t moduleType) {
    ModuleFile *moduleFile = findModuleFile(moduleType);
    return moduleFile ? &moduleFile->info : nullptr;
}

// written by the threads of the modules
static std::atomic<uint32_t> g_moduleLeds[eez::NUM_SLOTS];

uint32_t getModuleLeds(int slotIndex) {
    return slotIndex >= 0 && slotIndex < eez::NUM_SLOTS ? g_moduleLeds[slotIndex].load() : 0;
}

////////////////////////////////////////////////////////////////////////////////
// A module instance and its thread

struct ModuleInstance {
    int instanceId;
    ModuleFile *moduleFile;
    // The module tells its instances apart by the slot (init),
    // e.g. for its EEPROM file and serial number.
    int slotIndex;
    // the library name and the slot, for the messages
    char label[MAX_NAME_LENGTH];

    std::thread thread;
    std::mutex mutex;
    std::condition_variable changed;

    enum State { STARTING, RUNNING, FAILED };
    State state = STARTING;

    // the call waiting for the thread or made by it
    enum Call { CALL_NONE, CALL_TRANSMIT, CALL_SYNC_PULSE, CALL_END };
    Call call = CALL_NONE;

    // from transmit_start until transmit_poll returns the result
    bool transmitStarted = false;
    bool transmitDone = false;
    int transmitResult = 0;
    int transmitLength = 0;
    uint8_t txBuffer[FRAME_SIZE];
    uint8_t rxBuffer[FRAME_SIZE];

    void threadMain();
    // Ends the thread. No other call after it.
    void end();
};

void ModuleInstance::threadMain() {
    // the pointers of the module: only for bb3_module_host_call_*
    bb3_module_library_t library;
    char name[MAX_NAME_LENGTH];

    bool ok = bb3_module_host_load(instanceId, moduleFile->wasm, moduleFile->wasmSize, label, &library, sizeof(library), name, sizeof(name), FRAME_SIZE) != 0;
    uint32_t getLeds = 0;
    size_t numLeds = moduleFile->info.leds.size();
    if (ok) {
        if (library.front && numLeds > 0) {
            bb3_sim_front_t front;
            bb3_module_host_read(instanceId, (uint32_t)(uintptr_t)library.front, &front, sizeof(front));
            getLeds = (uint32_t)(uintptr_t)front.get_leds;
        }
        ok = bb3_module_host_call_init(instanceId, (uint32_t)(uintptr_t)library.init, slotIndex) != 0;
    }

    {
        std::lock_guard<std::mutex> lock(mutex);
        state = ok ? RUNNING : FAILED;
    }
    changed.notify_all();

    if (!ok) {
        bb3_module_host_unload(instanceId);
        return;
    }

    while (true) {
        Call currentCall;
        {
            std::unique_lock<std::mutex> lock(mutex);
            changed.wait(lock, [this] { return call != CALL_NONE; });
            currentCall = call;
        }

        if (currentCall == CALL_END) {
            bb3_module_host_unload(instanceId);
            return;
        }

        int result = 0;
        if (currentCall == CALL_TRANSMIT) {
            // txBuffer and rxBuffer are not used by the other threads until transmitDone
            result = bb3_module_host_call_transmit(instanceId, (uint32_t)(uintptr_t)library.transmit, txBuffer, rxBuffer, transmitLength);
            if (getLeds) {
                uint8_t states[BB3_SIM_MAX_LEDS];
                bb3_module_host_call_get_leds(instanceId, getLeds, states, (uint32_t)numLeds);
                uint32_t leds = 0;
                for (size_t i = 0; i < numLeds; i++) {
                    leds |= (uint32_t)(states[i] & 0xF) << (4 * i);
                }
                g_moduleLeds[slotIndex] = leds;
            }
        } else if (library.sync_pulse) {
            bb3_module_host_call_sync_pulse(instanceId, (uint32_t)(uintptr_t)library.sync_pulse);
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

void ModuleInstance::end() {
    {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock, [this] { return state != STARTING && (state == FAILED || call == CALL_NONE); });
        call = CALL_END;
    }
    changed.notify_all();
    thread.join();
}

////////////////////////////////////////////////////////////////////////////////
// The bridge

// the instance of each slot, until the module is taken out of it (destroy)
static ModuleInstance *g_slotInstances[eez::NUM_SLOTS];
static std::mutex g_slotInstancesMutex;

// a module type without a module file, e.g. MODULE_TYPE_UNKNOWN, is a module
// without firmware
static bool module_bridge_wasm_is_firmware_installed(uint8_t slotIndex, uint16_t moduleType) {
    (void)slotIndex;

    loadDynamicModuleLibraries();

    return findModuleFile(moduleType) != nullptr;
}

// The next module of the slot gets a new instance.
static void module_bridge_wasm_destroy(void *context) {
    ModuleInstance *instance = (ModuleInstance *)context;

    std::lock_guard<std::mutex> lock(g_slotInstancesMutex);
    instance->end();
    // no power stage and ~DIB_FAULT of the module
    eez::simulator::board::resetSlot(instance->slotIndex);
    g_moduleLeds[instance->slotIndex] = 0;
    g_slotInstances[instance->slotIndex] = nullptr;
    delete instance;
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
            return instance->moduleFile->info.moduleType == moduleType ? instance : nullptr;
        }

        ModuleFile *moduleFile = findModuleFile(moduleType);
        if (!moduleFile) {
            return nullptr;
        }

        instance = new ModuleInstance();
        instance->instanceId = ++g_lastInstanceId;
        instance->moduleFile = moduleFile;
        instance->slotIndex = slotIndex;
        snprintf(instance->label, sizeof(instance->label), "%s, slot %d", moduleFile->info.libraryName.c_str(), slotIndex + 1);

        g_slotInstances[slotIndex] = instance;
    }

    eez::simulator::board::resetSlot(slotIndex);

    instance->thread = std::thread([instance] { instance->threadMain(); });

    bool failed;
    {
        std::unique_lock<std::mutex> lock(instance->mutex);
        instance->changed.wait(lock, [instance] { return instance->state != ModuleInstance::STARTING; });
        failed = instance->state == ModuleInstance::FAILED;
    }
    if (failed) {
        eez::debug_log::report("error", "module", slotIndex, "Error starting module %s", instance->moduleFile->info.libraryName.c_str());
        module_bridge_wasm_destroy(instance);
        return nullptr;
    }

    DebugLogInfo(eez::debug_log::LEVEL_BASIC, "module", "module %s started for slot %d", instance->moduleFile->info.libraryName.c_str(), slotIndex + 1);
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
    module_bridge_wasm_sync_pulse,
    module_bridge_wasm_destroy
};
