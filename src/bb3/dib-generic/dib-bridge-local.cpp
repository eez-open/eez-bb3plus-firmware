/*
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <eez/conf-internal.h>
#include <bb3/assets.h>

#include "dib-bridge-local.h"

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)

#include <string.h>
#include <stdio.h>

#include <eez/flow/flow.h>

#include <bb3/psu/gui/data.h>

#include <bb3p-dib-module.h>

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

#define GET_DIB_MODULE_LIBRARY_FUNC_NAME "BB3P_get_dib_module_library"

typedef BB3P_DIBModuleLibrary *(*GetDibModuleLibraryFuncType)();

static BB3P_DIBModuleLibrary *g_dibModuleLibraries[16];
static int g_numDibModuleLibraries;

void getFromData(const uint8_t* data, uint8_t field_tag, uint8_t** field_address, uint32_t* field_length) {
    const uint8_t* ptr = data;
    while (true) {
        uint8_t tag = *ptr;
        ptr++;
        uint32_t length = *(uint32_t*)ptr;
        ptr += 4;
        if (tag == field_tag) {
            *field_address = (uint8_t*)ptr;
            *field_length = length;
            return;
        }
        else {
            ptr += length;
        }
        if (tag == 0) {
            break;
        }
    }
    *field_address = nullptr;
    *field_length = 0;
}

static const char *prefix = "dib-module-";
static const size_t prefix_len = 11;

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

void addDynamicDibModule(const char *fullpath) {
    if (g_numDibModuleLibraries == sizeof(g_dibModuleLibraries) / sizeof(g_dibModuleLibraries[0])) {
        printf("Too many dynamic DIB modules\n");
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
        printf("Error loading DIB module library: %s\n", fullpath);
        return;
    }

    // get_dib_module_library_func
    GetDibModuleLibraryFuncType get_dib_module_library_func;
#ifdef _WIN32
    get_dib_module_library_func = (GetDibModuleLibraryFuncType)GetProcAddress((HMODULE)handle, GET_DIB_MODULE_LIBRARY_FUNC_NAME);
#else
    get_dib_module_library_func = (GetDibModuleLibraryFuncType)dlsym(handle, GET_DIB_MODULE_LIBRARY_FUNC_NAME);
#endif
    if (!get_dib_module_library_func) {
        printf("Error getting \"get_dib_module_library\" function from DIB module library: % s\n", fullpath);
        return;
    }

    BB3P_DIBModuleLibrary *dib_module_library = get_dib_module_library_func();
    if (!dib_module_library) {
        printf("Error in get_dib_module_library call from DIB module library: % s\n", fullpath);
        return;
    }

    g_dibModuleLibraries[g_numDibModuleLibraries] = dib_module_library;

    g_numDibModuleLibraries++;
}

void enumDynamicDibModules() {
    char *dir = getExecutableDir();
    if (!dir) {
        fprintf(stderr, "Failed to get executable directory\n");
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
    snprintf(pattern, sizeof(pattern), "%s\\dib-module-*.dll", dir);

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
                    addDynamicDibModule(fullpath);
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

    char cwd[1024];
#ifdef _WIN32
    if (GetCurrentDirectoryA(sizeof(cwd), cwd)) {
#else
    if (getcwd(cwd, sizeof(cwd))) {
#endif
        printf("Current working directory: %s\n", cwd);
    }

}

void loadDynamicDibModuleLibraries() {
    static bool g_dynamicDibModulesLoaded = false;
    if (g_dynamicDibModulesLoaded) {
        return;
    }
    g_dynamicDibModulesLoaded = true;

    enumDynamicDibModules();

    int module_type_start_index = 0;
    for (module_type_start_index = 0; ; module_type_start_index++) {
        EnumItem* pEnumItem = eez::gui::g_enumDefinition_MODULE_TYPE + module_type_start_index;
        if (pEnumItem->menuLabel == 0) {
            break;
        }
    }

    for (int module_index = 0; module_index < g_numDibModuleLibraries; module_index++) {
        // a copy of a library is the same module type (see dib_bridge_local_init)
        bool copy = false;
        for (int i = 0; i < module_index; i++) {
            if (g_dibModuleLibraries[i]->module_type == g_dibModuleLibraries[module_index]->module_type) {
                copy = true;
            }
        }
        if (copy) {
            continue;
        }
        eez::gui::g_enumDefinition_MODULE_TYPE[module_type_start_index].value = g_dibModuleLibraries[module_index]->module_type;
        eez::gui::g_enumDefinition_MODULE_TYPE[module_type_start_index].menuLabel = g_dibModuleLibraries[module_index]->name;
        module_type_start_index++;
    }
}

// Same as the USB frames, large enough for the field samples of the data
// logging at 128 kSPS.
#define FRAME_SIZE 4096

// Library used by each slot. A library is one module instance (its state is
// in its globals), so the slots with the same module type get different
// libraries if there are copies of it (e.g. dib-module-dcp405plus2.dll), else
// they share it.
static int g_slotLibraryIndex[16] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };

// Module library transmit is synchronous, so the exchange is done in
// transmit_start and transmit_poll only returns its result.
struct DibBridgeLocalContext {
    BB3P_DIBModuleLibrary *dibModuleLibrary;
    void *moduleContext;

    bool transmitStarted;
    int transmitResult;
    uint8_t txBuffer[FRAME_SIZE];
    uint8_t rxBuffer[FRAME_SIZE];
};

static void *dib_bridge_local_init(uint8_t slotIndex, uint16_t moduleType) {
    loadDynamicDibModuleLibraries();

    const int numSlots = sizeof(g_slotLibraryIndex) / sizeof(g_slotLibraryIndex[0]);
    if (slotIndex >= numSlots) {
        return nullptr;
    }

    // the library of the type the slot used before, else the first one of the
    // type not used by another slot, else the first one of the type
    int libraryIndex = g_slotLibraryIndex[slotIndex];
    if (libraryIndex == -1 || g_dibModuleLibraries[libraryIndex]->module_type != moduleType) {
        libraryIndex = -1;
        for (int i = 0; i < g_numDibModuleLibraries; i++) {
            if (g_dibModuleLibraries[i]->module_type != moduleType) {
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

    g_slotLibraryIndex[slotIndex] = libraryIndex;
    BB3P_DIBModuleLibrary *dibModuleLibrary = g_dibModuleLibraries[libraryIndex];

    void *moduleContext = dibModuleLibrary->create_module_context();
    if (!moduleContext) {
        return nullptr;
    }

    DibBridgeLocalContext *context = new DibBridgeLocalContext();
    context->dibModuleLibrary = dibModuleLibrary;
    context->moduleContext = moduleContext;
    return context;
}

static int dib_bridge_local_transmit_start(void *context_, const uint8_t *in_data, int data_length) {
    DibBridgeLocalContext *context = (DibBridgeLocalContext *)context_;
    if (context->transmitStarted || data_length <= 0 || data_length > FRAME_SIZE) {
        return -1;
    }
    // module library takes non const in_data
    memcpy(context->txBuffer, in_data, data_length);
    context->transmitResult = context->dibModuleLibrary->transmit(context->moduleContext, context->txBuffer, context->rxBuffer, data_length);
    context->transmitStarted = true;
    return 0;
}

static int dib_bridge_local_transmit_poll(void *context_, uint8_t *out_data, int data_length) {
    DibBridgeLocalContext *context = (DibBridgeLocalContext *)context_;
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

static void dib_bridge_local_dib_sync_pulse(void *context_) {
    DibBridgeLocalContext *context = (DibBridgeLocalContext *)context_;
    if (context->dibModuleLibrary->dib_sync) {
        context->dibModuleLibrary->dib_sync(context->moduleContext);
    }
}

DibBridge g_dibBridgeLocal = {
    FRAME_SIZE,
    false,
    dib_bridge_local_init,
    dib_bridge_local_transmit_start,
    dib_bridge_local_transmit_poll,
    nullptr,
    nullptr,
    dib_bridge_local_dib_sync_pulse
};

#endif