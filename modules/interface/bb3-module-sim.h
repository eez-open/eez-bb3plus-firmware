/*
 * EEZ BB3+ module interface
 *
 * MIT License
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef BB3_MODULE_SIM_H
#define BB3_MODULE_SIM_H

// Helpers for a module built as a library for the BB3+ simulator, see
// "Running in the simulator" in docs/module_firmware.md. Only for the
// simulator build: include this file in the source file that implements
// bb3_get_module_library.

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#include <bb3-module.h>
#include <bb3-module-library.h>

// The size of the frames of the simulator,
// the largest frame bb3_module_library_t.transmit gets.
#define BB3_SIM_FRAME_SIZE 4096

////////////////////////////////////////////////////////////////////////////////
// The web simulator (Emscripten): there the module is a WebAssembly module of
// its own, and BB3+ gives it these functions.

#ifdef __EMSCRIPTEN__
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
// The module instance: the slot, the simulated mainboard and the name of the
// instance. The init function of bb3_module_library_t calls
// bb3_sim_instance_init first.

// The simulated mainboard (bb3_sim_board_t) and the slot of this instance (0
// is slot 1). bb3_sim_board is NULL where there is no board (the web
// simulator): then the module keeps its own model.
static const bb3_sim_board_t *bb3_sim_board;
static int bb3_sim_slot_index = -1;

// The name of the module in file names, e.g. "dcp405plus", and the name of
// this instance: the module name and the slot, e.g. "dcp405plus-slot2". The
// module in each slot has its own EEPROM file, serial number and test
// settings, also after a restart with other modules in the other slots.
static const char *bb3_sim_module_name = "";
static char bb3_sim_instance_name[64];

// The arguments of init (bb3_module_library_t) and the name of the module in
// file names.
static inline void bb3_sim_instance_init(const char *module_name, const bb3_sim_board_t *board, int slot_index) {
    bb3_sim_module_name = module_name;
    bb3_sim_board = board;
    bb3_sim_slot_index = slot_index;
    snprintf(bb3_sim_instance_name, sizeof(bb3_sim_instance_name), "%s-slot%d", module_name, slot_index + 1);
}

// A unique device ID for the get_unique_id callback (bb3_callbacks_t): 3 words
// made from the instance name, so the module in each slot has its own.
static inline void bb3_sim_get_unique_id(uint32_t words[3]) {
    for (uint32_t w = 0; w < 3; w++) {
        // FNV-1a, a different start for each word.
        uint32_t hash = 2166136261U ^ (w * 0x9E3779B9U);
        for (const char *p = bb3_sim_instance_name; *p; p++) {
            hash ^= (uint8_t)*p;
            hash *= 16777619U;
        }
        words[w] = hash;
    }
}

// The environment variable <NAME><suffix>, NAME in upper case with '_' for the
// characters other than letters and digits. NULL if it is not set.
static inline const char *bb3_sim_getenv(const char *name, const char *suffix) {
    char variable[96];
    size_t i;
    for (i = 0; name[i] && i < sizeof(variable) - 1; i++) {
        variable[i] = isalnum((unsigned char)name[i]) ? (char)toupper((unsigned char)name[i]) : '_';
    }
    snprintf(variable + i, sizeof(variable) - i, "%s", suffix);
    return getenv(variable);
}

// A test setting of the module: the number in the environment variable with
// the instance name as the prefix, else with the module name, 0 if neither is
// set. E.g. for the suffix "_U_OFFSET": DCP405PLUS_SLOT2_U_OFFSET for the
// DCP405+ in slot 2, DCP405PLUS_U_OFFSET for the DCP405+ in any slot.
static inline double bb3_sim_get_env_number(const char *suffix) {
    const char *value = bb3_sim_getenv(bb3_sim_instance_name, suffix);
    if (!value) {
        value = bb3_sim_getenv(bb3_sim_module_name, suffix);
    }
    return value ? atof(value) : 0;
}

////////////////////////////////////////////////////////////////////////////////
// The frame exchange of bb3_module_library_t.transmit. As on the SPI link, the
// frame that goes out was built before the frame that comes in was seen, so a
// reply comes one exchange after the request:
//
//   static int transmit(const uint8_t *in_data, uint8_t *out_data, int data_length) {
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
    // At most this many bytes (BB3_MIN_FRAME_SIZE or more) of each frame are
    // used, e.g. to test a link slower than the real one. 0: all. The frames
    // with the assets use all.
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
// exchange, the rest of the frame is zero (BB3_RECORD_TAG_NONE).
static inline void bb3_sim_build(bb3_sim_exchange_t *exchange, bb3_link_t *link, int data_length) {
    memset(exchange->tx_frame, 0, (size_t)data_length);
    uint32_t frame_size = (uint32_t)data_length;
    // The frames with the assets are not limited.
    if (exchange->frame_limit >= BB3_MIN_FRAME_SIZE && exchange->frame_limit < frame_size && !link->assets_sending) {
        frame_size = exchange->frame_limit;
    }
    bb3_link_build_frame(link, exchange->tx_frame, frame_size);
}

////////////////////////////////////////////////////////////////////////////////
// An EEPROM kept in the file <instance name>-eeprom.bin (e.g.
// dcp405plus-slot1-eeprom.bin) in the current directory (the directory of the
// simulator; in the web simulator the file is kept by the browser), so its
// data stay after a restart. An erased EEPROM is all 0xFF.

typedef struct {
    uint8_t *data;
    uint32_t size;
    char file_name[96];
} bb3_sim_eeprom_t;

// data: the EEPROM of size bytes, loaded from the file of the instance
// (after bb3_sim_instance_init).
static inline void bb3_sim_eeprom_init(bb3_sim_eeprom_t *eeprom, uint8_t *data, uint32_t size) {
    eeprom->data = data;
    eeprom->size = size;
    snprintf(eeprom->file_name, sizeof(eeprom->file_name), "%s-eeprom.bin", bb3_sim_instance_name);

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

#endif // BB3_MODULE_SIM_H
