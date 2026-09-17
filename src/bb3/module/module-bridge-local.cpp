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

#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include <eez/flow/flow.h>

#include <bb3/gui/data.h>

#include <bb3-module.h>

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

#define GET_MODULE_LIBRARY_FUNC_NAME "BB3_get_module_library"

typedef BB3_ModuleLibrary *(*GetModuleLibraryFuncType)();

static BB3_ModuleLibrary *g_moduleLibraries[MAX_MODULE_LIBRARIES];
static char g_moduleLibraryPaths[MAX_MODULE_LIBRARIES][1024];
static int g_numModuleLibraries;

static const char *prefix = "module-";
static const size_t prefix_len = 7;

char* getExecutableDir() {
    static char path[1024];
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

void addDynamicModule(const char *fullpath) {
    if (g_numModuleLibraries == sizeof(g_moduleLibraries) / sizeof(g_moduleLibraries[0])) {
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
        eez::debug_log::report("error", "module", -1, "Error getting \"get_module_library\" function from module library: %s", fullpath);
        return;
    }

    BB3_ModuleLibrary *module_library = get_module_library_func();
    if (!module_library) {
        eez::debug_log::report("error", "module", -1, "Error in get_module_library call from module library: %s", fullpath);
        return;
    }

    g_moduleLibraries[g_numModuleLibraries] = module_library;
    snprintf(g_moduleLibraryPaths[g_numModuleLibraries], sizeof(g_moduleLibraryPaths[0]), "%s", fullpath);

    g_numModuleLibraries++;
}

void enumDynamicModules() {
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
    char pattern[1024];
    snprintf(pattern, sizeof(pattern), "%s\\module-*.dll", dir);

    WIN32_FIND_DATAA findData;
    HANDLE hFind = FindFirstFileA(pattern, &findData);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            const char *filename = findData.cFileName;
            char fullpath[1024];
            snprintf(fullpath, sizeof(fullpath), "%s/%s", dir, filename);
#else
    DIR* d = opendir(dir);
    if (d) {
        struct dirent* entry;
        while ((entry = readdir(d)) != NULL) {
            // Check if regular file
            char fullpath[1024];
            snprintf(fullpath, sizeof(fullpath), "%s/%s", dir, entry->d_name);
            struct stat st;
            if (!(stat(fullpath, &st) == 0 && S_ISREG(st.st_mode))) continue;
            const char *filename = entry->d_name;

#endif
            if (strncmp(filename, prefix, prefix_len) == 0) {
                const char *start = filename + prefix_len;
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

namespace eez {
namespace gui {

// The module types of the simulator front panel (selectSlotModuleType): None,
// the types of the module libraries (filled by loadDynamicModuleLibraries) and
// the terminating item.
#if defined(EEZ_PLATFORM_SIMULATOR)
EnumItem g_enumDefinition_MODULE_TYPE[1 + MAX_MODULE_LIBRARIES + 1] = {
    { MODULE_TYPE_NONE, "None" }
};
#else
EnumItem g_enumDefinition_MODULE_TYPE[] = {
    { 0, 0 }
};
#endif

} // namespace gui
} // namespace eez

void loadDynamicModuleLibraries() {
    static bool g_dynamicModulesLoaded = false;
    if (g_dynamicModulesLoaded) {
        return;
    }
    g_dynamicModulesLoaded = true;

    enumDynamicModules();

    int module_type_start_index = 0;
    for (module_type_start_index = 0; ; module_type_start_index++) {
        EnumItem* pEnumItem = eez::gui::g_enumDefinition_MODULE_TYPE + module_type_start_index;
        if (pEnumItem->menuLabel == 0) {
            break;
        }
    }

    for (int module_index = 0; module_index < g_numModuleLibraries; module_index++) {
        // a copy of a library is the same module type (see module_bridge_local_init)
        bool copy = false;
        for (int i = 0; i < module_index; i++) {
            if (g_moduleLibraries[i]->module_type == g_moduleLibraries[module_index]->module_type) {
                copy = true;
            }
        }
        if (copy) {
            continue;
        }
        eez::gui::g_enumDefinition_MODULE_TYPE[module_type_start_index].value = g_moduleLibraries[module_index]->module_type;
        eez::gui::g_enumDefinition_MODULE_TYPE[module_type_start_index].menuLabel = g_moduleLibraries[module_index]->name;
        module_type_start_index++;
    }
}

// Same as the USB frames, large enough for the field samples of the data
// logging at 128 kSPS.
#define FRAME_SIZE 4096

// Library used by each slot. A library is one module instance (its state is
// in its globals), so the slots with the same module type get different
// libraries: copies of the library file (e.g. module-dcp405plus2.dll next
// to the executable), else a copy made by loadLibraryCopy.
static int g_slotLibraryIndex[16] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };

// Loads another instance of the library for the slot: a copy of the library
// file in the temp folder, the OS loads a file at another path as a new module
// with its own globals. -1 if it is not possible (e.g. the copy is still loaded
// by another simulator instance), then the slot shares the module instance.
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

    char dir[1024];
#ifdef _WIN32
    char tempDir[MAX_PATH + 1];
    DWORD n = GetTempPathA(sizeof(tempDir), tempDir);
    if (n == 0 || n > sizeof(tempDir)) {
        return -1;
    }
    snprintf(dir, sizeof(dir), "%sbb3-plus-simulator", tempDir);
    CreateDirectoryA(dir, NULL);
#else
    const char *tempDir = getenv("TMPDIR");
    snprintf(dir, sizeof(dir), "%s/bb3-plus-simulator", tempDir && *tempDir ? tempDir : "/tmp");
    mkdir(dir, 0700);
#endif

    char copyPath[1024];
    snprintf(copyPath, sizeof(copyPath), "%s/%.*s-slot%d%s", dir, (int)(ext - fileName), fileName, slotIndex + 1, ext);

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
    BB3_ModuleLibrary *moduleLibrary;
    void *moduleContext;

    bool transmitStarted;
    int transmitResult;
    uint8_t txBuffer[FRAME_SIZE];
    uint8_t rxBuffer[FRAME_SIZE];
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
    BB3_ModuleLibrary *moduleLibrary = g_moduleLibraries[libraryIndex];

    void *moduleContext = moduleLibrary->create_module_context();
    if (!moduleContext) {
        return nullptr;
    }

    ModuleBridgeLocalContext *context = new ModuleBridgeLocalContext();
    context->moduleLibrary = moduleLibrary;
    context->moduleContext = moduleContext;
    return context;
}

static int module_bridge_local_transmit_start(void *context_, const uint8_t *in_data, int data_length) {
    ModuleBridgeLocalContext *context = (ModuleBridgeLocalContext *)context_;
    if (context->transmitStarted || data_length <= 0 || data_length > FRAME_SIZE) {
        return -1;
    }
    // module library takes non const in_data
    memcpy(context->txBuffer, in_data, data_length);
    context->transmitResult = context->moduleLibrary->transmit(context->moduleContext, context->txBuffer, context->rxBuffer, data_length);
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
    memcpy(out_data, context->rxBuffer, data_length);
    return 1;
}

static void module_bridge_local_sync_pulse(void *context_) {
    ModuleBridgeLocalContext *context = (ModuleBridgeLocalContext *)context_;
    if (context->moduleLibrary->sync_pulse) {
        context->moduleLibrary->sync_pulse(context->moduleContext);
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
