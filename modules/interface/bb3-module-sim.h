#ifndef BB3_MODULE_SIM_H
#define BB3_MODULE_SIM_H

// Helpers for a module built as a library for the BB3+ simulator, see
// "Running in the simulator" in docs/module_firmware.md. Only for the
// simulator build: include this file in the source file that implements
// bb3_get_module_library, after the main header of the module (module_fields.h
// and bb3-module.h, which define bb3_link_t).

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#ifndef BB3_LINK_DEFINED
#error "include module_fields.h and then bb3-module.h before bb3-module-sim.h"
#endif

// The size of the frames of the simulator,
// the largest frame bb3_module_library_t.transmit gets.
#define BB3_SIM_FRAME_SIZE 4096

////////////////////////////////////////////////////////////////////////////////
// The web simulator (Emscripten): there the module is a WebAssembly module of
// its own, and BB3+ gives it these functions.

#ifdef __EMSCRIPTEN__
// The library name of this module instance. name keeps its value if it is
// longer than size - 1.
__attribute__((import_module("bb3"), import_name("library_name")))
void bb3_sim_host_library_name(char *name, uint32_t size);

// A file of the module, kept by the browser. Returns the number of bytes
// read, -1 if there is no such file.
__attribute__((import_module("bb3"), import_name("file_read")))
int bb3_sim_host_file_read(const char *file_name, uint8_t *data, uint32_t size);

// Returns 1 if the file is written.
__attribute__((import_module("bb3"), import_name("file_write")))
int bb3_sim_host_file_write(const char *file_name, const uint8_t *data, uint32_t size);
#endif

////////////////////////////////////////////////////////////////////////////////
// Time

// Microseconds of a monotonic clock, from any start.
static inline uint64_t bb3_sim_time_us(void) {
#ifdef _WIN32
    LARGE_INTEGER frequency, counter;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return (uint64_t)(counter.QuadPart * 1000000LL / frequency.QuadPart);
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000U + (uint64_t)ts.tv_nsec / 1000U;
#endif
}

////////////////////////////////////////////////////////////////////////////////
// The library name and the test settings

// The name of this library: its file name without "module-" and the extension,
// e.g. "dcp405plus" for module-dcp405plus.dll. For the same module in another
// slot the simulator loads a copy of the library with another file name, so
// the name tells the copies apart, e.g. for their EEPROM files. name keeps its
// value where the file name is not known (it is known on Windows, and in the
// web simulator BB3+ gives the name).
static inline void bb3_sim_get_library_name(char *name, size_t size) {
#ifdef __EMSCRIPTEN__
    bb3_sim_host_library_name(name, (uint32_t)size);
#elif defined(_WIN32)
    HMODULE module = NULL;
    char path[MAX_PATH] = "";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&bb3_sim_get_library_name, &module)) {
        GetModuleFileNameA(module, path, sizeof(path));
    }
    const char *base = strrchr(path, '\\');
    base = base ? base + 1 : path;
    if (strncmp(base, "module-", 7) == 0) {
        base += 7;
    }
    size_t n = strcspn(base, ".");
    if (n > 0 && n < size) {
        memcpy(name, base, n);
        name[n] = 0;
    }
#elif defined(__linux__)
    // the mapping of this function's address in /proc/self/maps names the file
    FILE *maps = fopen("/proc/self/maps", "r");
    if (!maps) {
        return;
    }
    unsigned long address = (unsigned long)(size_t)&bb3_sim_get_library_name;
    char line[1024];
    while (fgets(line, sizeof(line), maps)) {
        unsigned long start, end;
        if (sscanf(line, "%lx-%lx", &start, &end) != 2 || address < start || address >= end) {
            continue;
        }
        const char *path = strchr(line, '/');
        if (!path) {
            break;
        }
        const char *base = strrchr(path, '/') + 1;
        if (strncmp(base, "module-", 7) == 0) {
            base += 7;
        }
        size_t n = strcspn(base, ".\n");
        if (n > 0 && n < size) {
            memcpy(name, base, n);
            name[n] = 0;
        }
        break;
    }
    fclose(maps);
#else
    (void)name;
    (void)size;
#endif
}

// A unique device ID for a module in the simulator, e.g. for SYSTem:SNO?
// (bb3_scpi_serial_number): 3 words made from the library name, so each copy of
// the library (another slot) has its own.
static inline void bb3_sim_get_unique_id(const char *library_name, uint32_t words[3]) {
    for (uint32_t w = 0; w < 3; w++) {
        // FNV-1a, a different start for each word.
        uint32_t hash = 2166136261U ^ (w * 0x9E3779B9U);
        for (const char *p = library_name; *p; p++) {
            hash ^= (uint8_t)*p;
            hash *= 16777619U;
        }
        words[w] = hash;
    }
}

// The number in the environment variable <NAME><suffix>, 0 if it is not set.
// NAME is the library name in upper case, with '_' for the characters other
// than letters and digits, e.g. DCP405PLUS2_ADC_PPM for the library name
// "dcp405plus2" and the suffix "_ADC_PPM". For the test settings of a module.
static inline double bb3_sim_get_env_number(const char *library_name, const char *suffix) {
    char name[96];
    size_t i;
    for (i = 0; library_name[i] && i < sizeof(name) - 1; i++) {
        name[i] = isalnum((unsigned char)library_name[i]) ? (char)toupper((unsigned char)library_name[i]) : '_';
    }
    snprintf(name + i, sizeof(name) - i, "%s", suffix);
    const char *value = getenv(name);
    return value ? atof(value) : 0;
}

////////////////////////////////////////////////////////////////////////////////
// The frame exchange of bb3_module_library_t.transmit. As on the SPI link, the
// frame that goes out was built before the frame that comes in was seen, so a
// reply comes one exchange after the request:
//
//   static int transmit(void *context, uint8_t *in_data, uint8_t *out_data, int data_length) {
//       if (!bb3_sim_receive(&exchange, &link, in_data, out_data, data_length)) {
//           return -1;
//       }
//       ... the main loop of the module ...
//       bb3_sim_build(&exchange, &link, data_length);
//       return 0;
//   }

typedef struct {
    // The frame of the next exchange.
    uint8_t tx_frame[BB3_SIM_FRAME_SIZE];
    // At most this many bytes (64 or more) of each frame are used, e.g. to
    // test a link slower than the real one, 0: all. The frames with the
    // assets use all.
    uint32_t frame_limit;
} bb3_sim_exchange_t;

// The first part of transmit: out_data gets the frame built in the previous
// exchange, and the runtime the received frame. false if data_length is not
// valid, then transmit returns -1.
static inline bool bb3_sim_receive(bb3_sim_exchange_t *exchange, bb3_link_t *link, const uint8_t *in_data, uint8_t *out_data, int data_length) {
    if (data_length <= 0 || data_length > BB3_SIM_FRAME_SIZE) {
        return false;
    }
    memcpy(out_data, exchange->tx_frame, (size_t)data_length);
    bb3_link_on_frame_received(link, in_data, (uint32_t)data_length);
    return true;
}

// The last part of transmit, after the main loop: builds the frame of the next
// exchange, the rest of the frame is zero (BB3_FIELD_TAG_NONE).
static inline void bb3_sim_build(bb3_sim_exchange_t *exchange, bb3_link_t *link, int data_length) {
    memset(exchange->tx_frame, 0, (size_t)data_length);
    uint32_t frame_size = (uint32_t)data_length;
    // The frames with the assets are not limited.
    if (exchange->frame_limit >= 64 && exchange->frame_limit < frame_size && !link->assets_sending) {
        frame_size = exchange->frame_limit;
    }
    bb3_link_build_frame(link, exchange->tx_frame, frame_size);
}

////////////////////////////////////////////////////////////////////////////////
// An EEPROM kept in the file <library name>-eeprom.bin in the current
// directory (the directory of the simulator; in the web simulator the file is
// kept by the browser), so its data stay after a restart. An erased EEPROM is
// all 0xFF.

typedef struct {
    uint8_t *data;
    uint32_t size;
    char file_name[96];
} bb3_sim_eeprom_t;

// data: the EEPROM of size bytes, loaded from the file.
static inline void bb3_sim_eeprom_init(bb3_sim_eeprom_t *eeprom, uint8_t *data, uint32_t size, const char *library_name) {
    eeprom->data = data;
    eeprom->size = size;
    snprintf(eeprom->file_name, sizeof(eeprom->file_name), "%s-eeprom.bin", library_name);

    memset(data, 0xFF, size);
#ifdef __EMSCRIPTEN__
    bb3_sim_host_file_read(eeprom->file_name, data, size);
#else
    FILE *fp = fopen(eeprom->file_name, "rb");
    if (fp) {
        size_t n = fread(data, 1, size, fp);
        (void)n;
        fclose(fp);
    }
#endif
}

static inline bool bb3_sim_eeprom_read(bb3_sim_eeprom_t *eeprom, uint32_t address, void *data, uint32_t size) {
    if (address > eeprom->size || size > eeprom->size - address) {
        return false;
    }
    memcpy(data, eeprom->data + address, size);
    return true;
}

// Writes the whole EEPROM to the file.
static inline bool bb3_sim_eeprom_write(bb3_sim_eeprom_t *eeprom, uint32_t address, const void *data, uint32_t size) {
    if (address > eeprom->size || size > eeprom->size - address) {
        return false;
    }
    memcpy(eeprom->data + address, data, size);
#ifdef __EMSCRIPTEN__
    return bb3_sim_host_file_write(eeprom->file_name, eeprom->data, eeprom->size) == 1;
#else
    FILE *fp = fopen(eeprom->file_name, "wb");
    if (!fp) {
        return false;
    }
    bool ok = fwrite(eeprom->data, 1, eeprom->size, fp) == eeprom->size;
    fclose(fp);
    return ok;
#endif
}

////////////////////////////////////////////////////////////////////////////////
// The simulated mainboard (bb3_sim_board_t): BB3+ gives it before
// create_module_context, with the slot index of this module instance (one
// library per slot). bb3_sim_board is NULL where there is no board (the web
// simulator, an older BB3+ simulator): then the module keeps its own model.

static const bb3_sim_board_t *bb3_sim_board;
static int bb3_sim_slot_index = -1;

BB3_DLLEXPORT void bb3_sim_attach_board(const bb3_sim_board_t *board, int slot_index) {
    bb3_sim_board = board;
    bb3_sim_slot_index = slot_index;
}

#endif // BB3_MODULE_SIM_H
