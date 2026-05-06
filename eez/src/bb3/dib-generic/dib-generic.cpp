/*
 * EEZ DIB Generic
 * Copyright (C) 2015-present, Envox d.o.o.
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

#include <bb3/psu/gui/psu.h>
#include <bb3/assets.h>

#include "./dib-generic.h"

#if defined(EEZ_PLATFORM_SIMULATOR)

// for loadDynamicDibModules

#include <string.h>
#include <stdio.h>

#include <eez/flow/flow.h>

#include <bb3/dib-module.h>

#include <bb3/psu/gui/data.h>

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

#endif


namespace eez {
namespace dib_generic {

static const uint16_t MODULE_REVISION_R1B1  = 0x0101;

uint16_t g_currentModuleType;

#if defined(EEZ_PLATFORM_SIMULATOR)

#define INIT_FUNC_NAME "init"
#define SEND_FUNC_NAME "send"
#define RECEIVE_FUNC_NAME "receive"
#define TRANSMIT_FUNC_NAME "transmit"

typedef void (*InitFuncType)();
typedef int (*SendFuncType)(uint8_t* data, int data_length);
typedef int (*ReceiveFuncType)(uint8_t* data, int data_length);
typedef int (*TransmitFuncType)(uint8_t* in_data, uint8_t* out_data, int data_length);

struct DynamicDibModule {
    const char* name;
    uint16_t type;

    uint8_t *assets_data;
    uint32_t assets_data_length;

    SendFuncType send_func;
    ReceiveFuncType receive_func;
    TransmitFuncType transmit_func;
};

DynamicDibModule g_dynamicDibModules[16];
int g_numDynamicDibModules;

#endif // defined(EEZ_PLATFORM_SIMULATOR)

////////////////////////////////////////////////////////////////////////////////

struct GenericModule : public Module {
public:
    GenericModule() {
        moduleType = MODULE_TYPE_DIB_GENERIC;
        moduleName = "Generic";
        moduleBrand = "Envox";
        latestModuleRevision = MODULE_REVISION_R1B1;
        flashMethod = FLASH_METHOD_NONE;
        spiBaudRatePrescaler = 0;
        spiCrcCalculationEnable = false;

        numPowerChannels = 0;
        numOtherChannels = 0;
        isResyncSupported = false;

        testResult = TEST_OK;
    }

    void boot() override {
        Module::boot();
    }

    Module *createModule() override {
        GenericModule *module = new GenericModule();
        
        module->moduleType = g_currentModuleType;

        #if defined(EEZ_PLATFORM_SIMULATOR)
        for (int i = 0; i < g_numDynamicDibModules; i++) {
            if (g_dynamicDibModules[i].type == g_currentModuleType) {
                DynamicDibModule *dynamicDibModule = &g_dynamicDibModules[i];
                module->m_dynamicDibModule = dynamicDibModule;
                break;
            }
        }

        assert(module->m_dynamicDibModule != nullptr);

        module->assets = loadExternalAssets(
            module->m_dynamicDibModule->assets_data,
            module->m_dynamicDibModule->assets_data_length,
            nullptr
        );

        eez::flow::start(module->assets);

        #endif

        return module;
    }

    void initChannels() override {
    }

    void tick() override {
    }

    void onSpiIrq() override {
    }

    void onSpiDmaTransferCompleted(int status) override {
    }

    void onPowerDown() override {
    }

    void resync() override {
    }

    void writeUnsavedData() override {
    }

    int getSlotView(SlotViewType slotViewType, int slotIndex, int cursor) override {
        return getExternalAssetsPageId(assets, 1);
    }

    int getSlotSettingsPageId() override {
        return getExternalAssetsPageId(assets, 2);
    }

private:

#if defined(EEZ_PLATFORM_SIMULATOR)
    DynamicDibModule *m_dynamicDibModule;
#endif

    Assets *assets;
};

////////////////////////////////////////////////////////////////////////////////

static GenericModule g_genericModule;
Module *g_module = &g_genericModule;

////////////////////////////////////////////////////////////////////////////////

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

////////////////////////////////////////////////////////////////////////////////

#if defined(EEZ_PLATFORM_SIMULATOR)

#define INIT_FUNC_NAME "init"
#define SEND_FUNC_NAME "send"
#define RECEIVE_FUNC_NAME "receive"
#define TRANSMIT_FUNC_NAME "transmit"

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
    if (_NSGetExecutablePath(path, &size) == 0) {
        char *last_slash = strrchr(path, '/');
    }
    else {
        return NULL;  // Error
    }
#endif

    if (last_slash) {
        *last_slash = '\0';
    }
    return path;
}

void addDynamicDibModule(const char *filename, const char *start, const char *end) {
    if (g_numDynamicDibModules == sizeof(g_dynamicDibModules) / sizeof(DynamicDibModule)) {
        printf("Too many dynamic DIB modules\n");
        return;
    }

    // name
    size_t name_len = end - start;
    char* name = (char*)malloc(name_len + 1);
    if (!name) {
        printf("Memory allocation failed in addDynamicDibModule\n");
        return;
    }
    strncpy(name, start, name_len);
    name[name_len] = '\0';

    // handle
    void* handle;
#ifdef _WIN32
    handle = LoadLibraryA(filename);
#else
    handle = dlopen(filename, RTLD_LAZY);
#endif
    if (!handle) {
        printf("Error loading DIB module library: %s\n", filename);
        return;
    }

    // init_func
    InitFuncType init_func;
#ifdef _WIN32
    init_func = (InitFuncType)GetProcAddress((HMODULE)handle, INIT_FUNC_NAME);
#else
    init_func = (InitFuncType)dlsym(handle, INIT_FUNC_NAME);
#endif
    if (!init_func) {
        printf("Error getting \"init\" function from DIB module library: % s\n", filename);
        return;
    }    

    // send_func
    SendFuncType send_func;
#ifdef _WIN32
    send_func = (SendFuncType)GetProcAddress((HMODULE)handle, SEND_FUNC_NAME);
#else
    send_func = (SendFuncType)dlsym(handle, SEND_FUNC_NAME);
#endif
    if (!send_func) {
        printf("Error getting \"send\" function from DIB module library: % s\n", filename);
        return;
    }

    // receive_func
    ReceiveFuncType receive_func;
#ifdef _WIN32
    receive_func = (ReceiveFuncType)GetProcAddress((HMODULE)handle, RECEIVE_FUNC_NAME);
#else
    receive_func = (ReceiveFuncType)dlsym(handle, SEND_FUNC_NAME);
#endif
    if (!receive_func) {
        printf("Error getting \"receive\" function from DIB module library: % s\n", filename);
        return;
    }

    // receive_func
    TransmitFuncType transmit_func;
#ifdef _WIN32
    transmit_func = (TransmitFuncType)GetProcAddress((HMODULE)handle, TRANSMIT_FUNC_NAME);
#else
    transmit_func = (TransmitFuncType)dlsym(handle, TRANSMIT_FUNC_NAME);
#endif
    if (!transmit_func) {
        printf("Error getting \"transmit\" function from DIB module library: % s\n", filename);
        return;
    }

    init_func();

    g_dynamicDibModules[g_numDynamicDibModules].name = name;

    // retrieve data
    uint8_t in_data[1024];
    transmit_func(in_data, in_data, sizeof(in_data));

    uint8_t *fieldAddress;
    uint32_t fieldLength;

    // type
    getFromData(in_data, FIELD_TAG_TYPE, &fieldAddress, &fieldLength);
    if (fieldAddress == nullptr) {
        printf("Missing type field in DIB module: %s\n", filename);
        return;
    }
    if (fieldLength != sizeof(uint16_t)) {
        printf("Invalid type field length in DIB module: %s\n", filename);
        return;
    }

    g_dynamicDibModules[g_numDynamicDibModules].type = *(uint16_t*)fieldAddress;
    
    // assets
    getFromData(in_data, FIELD_TAG_ASSETS, &fieldAddress, &fieldLength);
    if (fieldAddress == nullptr) {
        printf("Missing assets field in DIB module: %s\n", filename);
        return;
    }

    g_dynamicDibModules[g_numDynamicDibModules].assets_data = (uint8_t*)malloc(fieldLength);
    if (!g_dynamicDibModules[g_numDynamicDibModules].assets_data) {
        printf("Memory allocation failed in addDynamicDibModule for assets\n");
        return;
    }
    memcpy(g_dynamicDibModules[g_numDynamicDibModules].assets_data, fieldAddress, fieldLength);
    g_dynamicDibModules[g_numDynamicDibModules].assets_data_length = fieldLength;

    // store function pointers
    g_dynamicDibModules[g_numDynamicDibModules].send_func = send_func;
    g_dynamicDibModules[g_numDynamicDibModules].receive_func = receive_func;
    g_dynamicDibModules[g_numDynamicDibModules].transmit_func = transmit_func;

    g_numDynamicDibModules++;
}

void enumDynamicDibModules() {
    char *dir = getExecutableDir();
    if (!dir) {
        fprintf(stderr, "Failed to get executable directory\n");
        return;
    }

    const char *prefix = "dib-module-";
    size_t prefix_len = strlen(prefix);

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
                    addDynamicDibModule(filename, start, end);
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

void loadDynamicDibModules() {
    enumDynamicDibModules();

    int module_type_start_index = 0;
    for (module_type_start_index = 0; ; module_type_start_index++) {
        EnumItem* pEnumItem = eez::gui::g_enumDefinition_MODULE_TYPE + module_type_start_index;
        if (pEnumItem->menuLabel == 0) {
            break;
        }
    }

    for (int module_index = 0; module_index < g_numDynamicDibModules; module_index++) {
        eez::gui::g_enumDefinition_MODULE_TYPE[module_type_start_index + module_index].value = g_dynamicDibModules[module_index].type;
        eez::gui::g_enumDefinition_MODULE_TYPE[module_type_start_index + module_index].menuLabel = g_dynamicDibModules[module_index].name;
    }
}

#endif

} // namespace dib_generic

} // namespace eez