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

#include <eez/conf-internal.h>
#include <bb3/debug_log.h>
#include <bb3/assets.h>

#include "module.h"
#include "module-bridge-local.h"

#include <bb3/platform/platform.h>
#if defined(EEZ_PLATFORM_SIMULATOR)
#include <bb3/platform/simulator/board.h>
#endif

#include <limits.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include <filesystem>
#include <string>

#include <eez/flow/flow.h>

#include <bb3-protocol.h>
#include <bb3-module-library.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <dlfcn.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

#define GET_MODULE_LIBRARY_FUNC_NAME "bb3_get_module_library"

typedef bb3_module_library_t *(*GetModuleLibraryFuncType)();

// the longest path of a module library file and of the folders used here
static const size_t MAX_LIBRARY_PATH_LENGTH = 1024;

static bb3_module_library_t *g_moduleLibraries[MAX_MODULE_LIBRARIES];
static char g_moduleLibraryPaths[MAX_MODULE_LIBRARIES][MAX_LIBRARY_PATH_LENGTH];
static int g_numModuleLibraries;

// the library file names: module-<name>.dll (.so, .dylib)
static const char LIBRARY_FILE_PREFIX[] = "module-";
static const size_t LIBRARY_FILE_PREFIX_LENGTH = sizeof(LIBRARY_FILE_PREFIX) - 1;

static char *getExecutableDir() {
    static char path[MAX_LIBRARY_PATH_LENGTH];
    memset(path, 0, sizeof(path));

#ifdef _WIN32
    GetModuleFileNameA(NULL, path, sizeof(path));
    char *last_slash = strrchr(path, '\\');
#elif defined(__linux__)
    ssize_t len = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (len != -1) path[len] = '\0';
    char *last_slash = strrchr(path, '/');
#elif defined(__APPLE__)
    uint32_t size = sizeof(path);
    if (_NSGetExecutablePath(path, &size) != 0) {
        return NULL;  // Error
    }
    char *last_slash = strrchr(path, '/');
#endif

    if (last_slash) {
        *last_slash = '\0';
    }
    return path;
}

static void addDynamicModule(const char *fullpath) {
    if (g_numModuleLibraries == MAX_MODULE_LIBRARIES) {
        eez::debug_log::report("error", "module", -1, "Too many dynamic modules");
        return;
    }

    // handle
    void* handle;
#ifdef _WIN32
    handle = LoadLibraryA(fullpath);
#else
    handle = dlopen(fullpath, RTLD_LAZY);
#endif
    if (!handle) {
        eez::debug_log::report("error", "module", -1, "Error loading module library: %s", fullpath);
        return;
    }

    // get_module_library_func
    GetModuleLibraryFuncType get_module_library_func;
#ifdef _WIN32
    get_module_library_func = (GetModuleLibraryFuncType)GetProcAddress((HMODULE)handle, GET_MODULE_LIBRARY_FUNC_NAME);
#else
    get_module_library_func = (GetModuleLibraryFuncType)dlsym(handle, GET_MODULE_LIBRARY_FUNC_NAME);
#endif
    if (!get_module_library_func) {
        eez::debug_log::report("error", "module", -1, "Error getting the function %s from the module library: %s", GET_MODULE_LIBRARY_FUNC_NAME, fullpath);
        return;
    }

    bb3_module_library_t *module_library = get_module_library_func();
    if (!module_library) {
        eez::debug_log::report("error", "module", -1, "%s returned NULL in the module library: %s", GET_MODULE_LIBRARY_FUNC_NAME, fullpath);
        return;
    }

    g_moduleLibraries[g_numModuleLibraries] = module_library;
    snprintf(g_moduleLibraryPaths[g_numModuleLibraries], sizeof(g_moduleLibraryPaths[0]), "%s", fullpath);

    g_numModuleLibraries++;
}

static void enumDynamicModules() {
    char *dir = getExecutableDir();
    if (!dir) {
        eez::debug_log::report("error", "module", -1, "Failed to get executable directory");
        return;
    }

#ifdef _WIN32
    const char *ext = ".dll";
#elif __linux__
    const char *ext = ".so";
#elif __APPLE__
    const char *ext = ".dylib";
#endif

#ifdef _WIN32
    char pattern[MAX_LIBRARY_PATH_LENGTH];
    snprintf(pattern, sizeof(pattern), "%s\\%s*.dll", dir, LIBRARY_FILE_PREFIX);

    WIN32_FIND_DATAA findData;
    HANDLE hFind = FindFirstFileA(pattern, &findData);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            const char *filename = findData.cFileName;
            char fullpath[MAX_LIBRARY_PATH_LENGTH];
            snprintf(fullpath, sizeof(fullpath), "%s/%s", dir, filename);
#else
    DIR* d = opendir(dir);
    if (d) {
        struct dirent* entry;
        while ((entry = readdir(d)) != NULL) {
            // Check if regular file
            char fullpath[MAX_LIBRARY_PATH_LENGTH];
            snprintf(fullpath, sizeof(fullpath), "%s/%s", dir, entry->d_name);
            struct stat st;
            if (!(stat(fullpath, &st) == 0 && S_ISREG(st.st_mode))) continue;
            const char *filename = entry->d_name;

#endif
            if (strncmp(filename, LIBRARY_FILE_PREFIX, LIBRARY_FILE_PREFIX_LENGTH) == 0) {
                const char *start = filename + LIBRARY_FILE_PREFIX_LENGTH;
                const char *end = strrchr(start, '.');
                if (end && strcmp(end, ext) == 0) {
                    addDynamicModule(fullpath);
                }
            }

#ifdef _WIN32
        } while (FindNextFileA(hFind, &findData));
        FindClose(hFind);
    }
#else
        }
        closedir(d);
    }
#endif
}

void loadDynamicModuleLibraries() {
    static bool g_dynamicModulesLoaded = false;
    if (g_dynamicModulesLoaded) {
        return;
    }
    g_dynamicModulesLoaded = true;

    enumDynamicModules();
}

int getNumModuleLibraries() {
    return g_numModuleLibraries;
}

const bb3_module_library_t *getModuleLibrary(int index) {
    return index >= 0 && index < g_numModuleLibraries ? g_moduleLibraries[index] : nullptr;
}

// Same as the USB frames, large enough for the field samples of the data
// logging at 128 kSPS.
#define FRAME_SIZE 4096

// Library used by each slot. A library is one module instance (its state is
// in its globals), so the slots with the same module type get different
// libraries: a copy of the library file made by loadLibraryCopy. The module
// tells its instances apart by the slot (init).
static int g_slotLibraryIndex[eez::NUM_SLOTS] = { -1, -1, -1, -1, -1 };

// Loads another instance of the library for the slot: a copy of the library
// file in the folder "module-copies" of the data folder, the OS loads a file at
// another path as a new module with its own globals. -1 if it is not possible
// (e.g. the copy is still loaded by another simulator instance with the same
// data folder), then the slot shares the module instance.
static int loadLibraryCopy(int libraryIndex, uint8_t slotIndex) {
    const char *path = g_moduleLibraryPaths[libraryIndex];

    const char *fileName = strrchr(path, '/');
#ifdef _WIN32
    const char *fileName2 = strrchr(path, '\\');
    if (fileName2 > fileName) {
        fileName = fileName2;
    }
#endif
    fileName = fileName ? fileName + 1 : path;

    const char *ext = strrchr(fileName, '.');
    if (!ext) {
        return -1;
    }

    std::string dir = eez::platform::getDataFolderPath() + "/module-copies";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);

    char copyPath[MAX_LIBRARY_PATH_LENGTH];
    snprintf(copyPath, sizeof(copyPath), "%s/%.*s-slot%d%s", dir.c_str(), (int)(ext - fileName), fileName, slotIndex + 1, ext);

    bool copied = false;
#ifdef _WIN32
    copied = CopyFileA(path, copyPath, FALSE) != 0;
#else
    FILE *src = fopen(path, "rb");
    if (src) {
        FILE *dst = fopen(copyPath, "wb");
        if (dst) {
            copied = true;
            char buffer[65536];
            size_t count;
            while ((count = fread(buffer, 1, sizeof(buffer), src)) > 0) {
                if (fwrite(buffer, 1, count, dst) != count) {
                    copied = false;
                    break;
                }
            }
            fclose(dst);
        }
        fclose(src);
    }
#endif
    if (!copied) {
        eez::debug_log::report("warning", "module", slotIndex, "Can't copy module library %s to %s, slot %d shares the module instance", path, copyPath, slotIndex + 1);
        return -1;
    }

    int copyIndex = g_numModuleLibraries;
    addDynamicModule(copyPath);
    if (g_numModuleLibraries == copyIndex || g_moduleLibraries[copyIndex]->module_type != g_moduleLibraries[libraryIndex]->module_type) {
        return -1;
    }

    DebugLogInfo(eez::debug_log::LEVEL_BASIC, "module", "module library copy %s loaded for slot %d", copyPath, slotIndex + 1);
    return copyIndex;
}

// Module library transmit is synchronous, so the exchange is done in
// transmit_start and transmit_poll only returns its result.
struct ModuleBridgeLocalContext {
    bb3_module_library_t *moduleLibrary;
    uint8_t slotIndex;

    bool transmitStarted;
    int transmitResult;
    uint8_t txBuffer[FRAME_SIZE];
    uint8_t rxBuffer[FRAME_SIZE];

    // EEZ_BB3_SIM_ASSETS_LOST: the assets requests sent to the module, a frame
    // of the assets of the last one is to be lost, the frames of these assets
    // so far
    unsigned assetsRequests;
    bool assetsLost;
    unsigned assetsFrames;
};

// a module type without library, e.g. MODULE_TYPE_UNKNOWN, is a module without
// firmware
static bool module_bridge_local_is_firmware_installed(uint8_t slotIndex, uint16_t moduleType) {
    (void)slotIndex;

    loadDynamicModuleLibraries();

    for (int i = 0; i < g_numModuleLibraries; i++) {
        if (g_moduleLibraries[i]->module_type == moduleType) {
            return true;
        }
    }

    return false;
}

static void *module_bridge_local_init(uint8_t slotIndex, uint16_t moduleType) {
    loadDynamicModuleLibraries();

    const int numSlots = sizeof(g_slotLibraryIndex) / sizeof(g_slotLibraryIndex[0]);
    if (slotIndex >= numSlots) {
        return nullptr;
    }

    // the library of the type the slot used before, else the first one of the
    // type not used by another slot, else the first one of the type
    int libraryIndex = g_slotLibraryIndex[slotIndex];
    if (libraryIndex == -1 || g_moduleLibraries[libraryIndex]->module_type != moduleType) {
        libraryIndex = -1;
        for (int i = 0; i < g_numModuleLibraries; i++) {
            if (g_moduleLibraries[i]->module_type != moduleType) {
                continue;
            }
            bool usedByOtherSlot = false;
            for (int j = 0; j < numSlots; j++) {
                if (j != slotIndex && g_slotLibraryIndex[j] == i) {
                    usedByOtherSlot = true;
                }
            }
            if (libraryIndex == -1 || !usedByOtherSlot) {
                libraryIndex = i;
            }
            if (!usedByOtherSlot) {
                break;
            }
        }
    }

    if (libraryIndex == -1) {
        return nullptr;
    }

    // used by another slot: this slot gets its own module instance
    bool usedByOtherSlot = false;
    for (int j = 0; j < numSlots; j++) {
        if (j != slotIndex && g_slotLibraryIndex[j] == libraryIndex) {
            usedByOtherSlot = true;
        }
    }
    if (usedByOtherSlot) {
        int copyIndex = loadLibraryCopy(libraryIndex, slotIndex);
        if (copyIndex != -1) {
            libraryIndex = copyIndex;
        }
    }

    g_slotLibraryIndex[slotIndex] = libraryIndex;
    bb3_module_library_t *moduleLibrary = g_moduleLibraries[libraryIndex];

    const bb3_sim_board_t *board = nullptr;
#if defined(EEZ_PLATFORM_SIMULATOR)
    // a new module instance: no power stage on the board until it sets one
    eez::simulator::board::resetSlot(slotIndex);
    board = eez::simulator::board::get();
#endif

    if (!moduleLibrary->init(board, slotIndex)) {
        return nullptr;
    }

    ModuleBridgeLocalContext *context = new ModuleBridgeLocalContext();
    context->moduleLibrary = moduleLibrary;
    context->slotIndex = slotIndex;
    return context;
}

#if defined(EEZ_PLATFORM_SIMULATOR)
// A test hook, the environment variable <name>=<slot>:[<start>:]<ms>: it acts on
// the module in the slot for <ms>, from <start> ms (default 0) after the first
// frame sent to a module.
struct SimTestHook {
    int slotIndex = -1;
    uint32_t start = 0;
    uint32_t ms = 0;
    uint32_t startTime = eez::millis();

    explicit SimTestHook(const char *name) {
        const char *value = getenv(name);
        int slot = 0;
        unsigned n1 = 0, n2 = 0;
        int count = value ? sscanf(value, "%d:%u:%u", &slot, &n1, &n2) : 0;
        if (count == 3) {
            slotIndex = slot - 1;
            start = n1;
            ms = n2;
        } else if (count == 2) {
            slotIndex = slot - 1;
            ms = n1;
        }
    }

    bool isActive(uint8_t slot) const {
        uint32_t elapsed = eez::millis() - startTime;
        return slotIndex == slot && elapsed >= start && elapsed - start < ms;
    }
};

// The value of the first record with the tag in the frame, nullptr if there is
// none. The records up to the first one that goes past the end of the frame.
static const uint8_t *findRecord(const uint8_t *frame, int length, uint16_t recordTag, uint32_t &valueLength) {
    uint32_t pos = 0;
    while (pos + BB3_RECORD_HEADER_SIZE <= (uint32_t)length) {
        uint16_t tag;
        uint32_t recordLength;
        memcpy(&tag, frame + pos, sizeof(tag));
        memcpy(&recordLength, frame + pos + sizeof(tag), sizeof(recordLength));
        if (tag == BB3_RECORD_TAG_NONE) {
            break;
        }
        pos += BB3_RECORD_HEADER_SIZE;
        if (recordLength > (uint32_t)length - pos) {
            break;
        }
        if (tag == recordTag) {
            valueLength = recordLength;
            return frame + pos;
        }
        pos += recordLength;
    }
    return nullptr;
}

static bool hasRecord(const uint8_t *frame, int length, uint16_t recordTag) {
    uint32_t valueLength;
    return findRecord(frame, length, recordTag, valueLength) != nullptr;
}

// EEZ_BB3_SIM_SCPI_DEAF: the module doesn't get the frames with a SCPI request
// (it gets empty frames instead), the other frames go through: a module that
// talks but doesn't answer SCPI.
static bool isScpiDeaf(uint8_t slotIndex, const uint8_t *frame, int length) {
    static const SimTestHook hook("EEZ_BB3_SIM_SCPI_DEAF");
    return hook.isActive(slotIndex) && hasRecord(frame, length, BB3_RECORD_TAG_SCPI_REQUEST);
}

// EEZ_BB3_SIM_MUTE: BB3+ gets empty frames from the module, the exchanges
// succeed and the module still gets the frames of BB3+: a module that stopped
// sending, as with a stuck USB IN transfer (ISSUES DCP-13).
static bool isMuted(uint8_t slotIndex) {
    static const SimTestHook hook("EEZ_BB3_SIM_MUTE");
    return hook.isActive(slotIndex);
}

// EEZ_BB3_SIM_ASSETS_LOST=<slot>:<first>[-<last>][:<frame>]: the assets the
// module in the slot sends for the assets requests <first> to <last> (counted
// from 1, the request at the boot; without <last> all from <first> on) are
// lost, as with a broken SPI link: the exchange of their frame <frame> fails.
// Frame 1 has the firmware description and the first chunk of the assets, so
// with 1 nothing of the module comes; with 2 (the default) BB3+ gets the
// description, but not the assets.
struct AssetsLostHook {
    int slotIndex = -1;
    unsigned long first = 0;
    unsigned long last = 0;
    unsigned long frame = 2;

    AssetsLostHook() {
        const char *value = getenv("EEZ_BB3_SIM_ASSETS_LOST");
        if (!value) {
            return;
        }
        char *end;
        long slot = strtol(value, &end, 10);
        if (*end != ':') {
            return;
        }
        first = strtoul(end + 1, &end, 10);
        last = ULONG_MAX;
        if (*end == '-') {
            last = strtoul(end + 1, &end, 10);
        }
        if (*end == ':') {
            frame = strtoul(end + 1, &end, 10);
        }
        slotIndex = (int)slot - 1;
    }
};

static const AssetsLostHook &getAssetsLostHook() {
    static const AssetsLostHook hook;
    return hook;
}

// the frame sent to the module (txBuffer) can be an assets request
static void onAssetsLostTransmit(ModuleBridgeLocalContext *context, int length) {
    const AssetsLostHook &hook = getAssetsLostHook();
    if (hook.slotIndex == context->slotIndex && hasRecord(context->txBuffer, length, BB3_RECORD_TAG_ASSETS)) {
        context->assetsRequests++;
        context->assetsLost = context->assetsRequests >= hook.first && context->assetsRequests <= hook.last;
        context->assetsFrames = 0;
    }
}

// The frame from the module has the first chunk of the assets. The frames
// right after a request can have chunks of the assets sent before it.
static bool isFirstAssetsFrame(const uint8_t *frame) {
    uint32_t valueLength;
    const uint8_t *value = findRecord(frame, FRAME_SIZE, BB3_RECORD_TAG_ASSETS, valueLength);
    bb3_assets_chunk_header_t chunk;
    if (!value || valueLength < sizeof(chunk)) {
        return false;
    }
    memcpy(&chunk, value, sizeof(chunk));
    return chunk.offset == 0;
}

// the frame from the module (rxBuffer) doesn't reach BB3+
static bool isAssetsFrameLost(ModuleBridgeLocalContext *context) {
    if (!context->assetsLost) {
        return false;
    }
    if (context->assetsFrames > 0 || isFirstAssetsFrame(context->rxBuffer)) {
        context->assetsFrames++;
    }
    if (context->assetsFrames == getAssetsLostHook().frame) {
        context->assetsLost = false;
        return true;
    }
    return false;
}
#endif

static int module_bridge_local_transmit_start(void *context_, const uint8_t *in_data, int data_length) {
    ModuleBridgeLocalContext *context = (ModuleBridgeLocalContext *)context_;
    if (context->transmitStarted || data_length <= 0 || data_length > FRAME_SIZE) {
        return -1;
    }
    // a copy: the simulator can blank it (isScpiDeaf)
    memcpy(context->txBuffer, in_data, data_length);
#if defined(EEZ_PLATFORM_SIMULATOR)
    if (isScpiDeaf(context->slotIndex, context->txBuffer, data_length)) {
        memset(context->txBuffer, 0, data_length);
    }
    onAssetsLostTransmit(context, data_length);
#endif
    context->transmitResult = context->moduleLibrary->transmit(context->txBuffer, context->rxBuffer, data_length);
    context->transmitStarted = true;
    return 0;
}

static int module_bridge_local_transmit_poll(void *context_, uint8_t *out_data, int data_length) {
    ModuleBridgeLocalContext *context = (ModuleBridgeLocalContext *)context_;
    if (!context->transmitStarted || data_length <= 0 || data_length > FRAME_SIZE) {
        return -1;
    }
    context->transmitStarted = false;
    if (context->transmitResult != 0) {
        return -1;
    }
#if defined(EEZ_PLATFORM_SIMULATOR)
    if (isAssetsFrameLost(context)) {
        return -1;
    }
    if (isMuted(context->slotIndex)) {
        memset(out_data, 0, data_length);
        return 1;
    }
#endif
    memcpy(out_data, context->rxBuffer, data_length);
    return 1;
}

static void module_bridge_local_sync_pulse(void *context_) {
    ModuleBridgeLocalContext *context = (ModuleBridgeLocalContext *)context_;
    if (context->moduleLibrary->sync_pulse) {
        context->moduleLibrary->sync_pulse();
    }
}

ModuleBridge g_moduleBridgeLocal = {
    FRAME_SIZE,
    false,
    module_bridge_local_is_firmware_installed,
    module_bridge_local_init,
    module_bridge_local_transmit_start,
    module_bridge_local_transmit_poll,
    nullptr,
    nullptr,
    module_bridge_local_sync_pulse
};
