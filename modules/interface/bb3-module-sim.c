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

// Helpers for a module built as a library for the BB3+ simulator, see
// bb3-module-sim.h.

// clock_gettime of POSIX, also with -std=c99 or c11
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "bb3-module-sim.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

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

// The functions of bb3_sim_board_t. size is the size of the structure, the time is a
// double because a 64 bit integer can't be given to JavaScript.
__attribute__((import_module("bb3"), import_name("board_set_power_stage")))
void bb3_sim_host_board_set_power_stage(int slot_index, const bb3_sim_power_stage_t *stage, uint32_t size);
__attribute__((import_module("bb3"), import_name("board_get_power_point")))
void bb3_sim_host_board_get_power_point(int slot_index, double time_us, bb3_sim_power_point_t *point, uint32_t size);
__attribute__((import_module("bb3"), import_name("board_set_load")))
void bb3_sim_host_board_set_load(int slot_index, float ohm);
__attribute__((import_module("bb3"), import_name("board_get_load")))
float bb3_sim_host_board_get_load(int slot_index);
__attribute__((import_module("bb3"), import_name("board_set_dib_fault")))
void bb3_sim_host_board_set_dib_fault(int slot_index, int pull_low);
__attribute__((import_module("bb3"), import_name("board_is_dib_fault_low")))
int bb3_sim_host_board_is_dib_fault_low(void);
__attribute__((import_module("bb3"), import_name("board_take_dib_fault_edge")))
int bb3_sim_host_board_take_dib_fault_edge(int slot_index);

static void bb3_sim_board_set_power_stage(int slot_index, const bb3_sim_power_stage_t *stage) {
    bb3_sim_host_board_set_power_stage(slot_index, stage, sizeof(*stage));
}

static void bb3_sim_board_get_power_point(int slot_index, uint64_t time_us, bb3_sim_power_point_t *point) {
    bb3_sim_host_board_get_power_point(slot_index, (double)time_us, point, sizeof(*point));
}

static void bb3_sim_board_set_dib_fault(int slot_index, bool pull_low) {
    bb3_sim_host_board_set_dib_fault(slot_index, pull_low);
}

static bool bb3_sim_board_is_dib_fault_low(void) {
    return bb3_sim_host_board_is_dib_fault_low() != 0;
}

static bool bb3_sim_board_take_dib_fault_edge(int slot_index) {
    return bb3_sim_host_board_take_dib_fault_edge(slot_index) != 0;
}

// the simulated mainboard in the memory of the module
static const bb3_sim_board_t bb3_sim_host_board = {
    bb3_sim_board_set_power_stage,
    bb3_sim_board_get_power_point,
    bb3_sim_host_board_set_load,
    bb3_sim_host_board_get_load,
    bb3_sim_board_set_dib_fault,
    bb3_sim_board_is_dib_fault_low,
    bb3_sim_board_take_dib_fault_edge,
};
#endif

// Time

uint64_t bb3_sim_time_us(void) {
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

// The module instance

const bb3_sim_board_t *bb3_sim_board;
int bb3_sim_slot_index = -1;
char bb3_sim_instance_name[BB3_SIM_INSTANCE_NAME_SIZE];

// the name of the module in file names, e.g. "dcp405plus"
static const char *bb3_sim_module_name = "";

void bb3_sim_instance_init(const char *module_name, const bb3_sim_board_t *board, int slot_index) {
    bb3_sim_module_name = module_name;
#ifdef __EMSCRIPTEN__
    // BB3+ can't give a pointer to the module, which has its own memory
    (void)board;
    bb3_sim_board = &bb3_sim_host_board;
#else
    bb3_sim_board = board;
#endif
    bb3_sim_slot_index = slot_index;
    snprintf(bb3_sim_instance_name, sizeof(bb3_sim_instance_name), "%s-slot%d", module_name, slot_index + 1);
}

void bb3_sim_get_unique_id(uint32_t words[3]) {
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
static const char *bb3_sim_getenv(const char *name, const char *suffix) {
    char variable[96];
    size_t i;
    for (i = 0; name[i] && i < sizeof(variable) - 1; i++) {
        variable[i] = isalnum((unsigned char)name[i]) ? (char)toupper((unsigned char)name[i]) : '_';
    }
    snprintf(variable + i, sizeof(variable) - i, "%s", suffix);
    return getenv(variable);
}

double bb3_sim_get_env_number(const char *suffix) {
    const char *value = bb3_sim_getenv(bb3_sim_instance_name, suffix);
    if (!value) {
        value = bb3_sim_getenv(bb3_sim_module_name, suffix);
    }
    return value ? atof(value) : 0;
}

// The frame exchange

bool bb3_sim_receive(bb3_sim_exchange_t *exchange, bb3_link_t *link, const uint8_t *in_data, uint8_t *out_data, int data_length) {
    if (data_length <= 0 || data_length > BB3_SIM_FRAME_SIZE) {
        return false;
    }
    memcpy(out_data, exchange->tx_frame, (size_t)data_length);
    bb3_link_on_frame_received(link, in_data, (uint32_t)data_length);
    return true;
}

void bb3_sim_build(bb3_sim_exchange_t *exchange, bb3_link_t *link, int data_length) {
    memset(exchange->tx_frame, 0, (size_t)data_length);
    uint32_t frame_size = (uint32_t)data_length;
    // The frames with the assets are not limited.
    if (exchange->frame_limit >= BB3_MIN_FRAME_SIZE && exchange->frame_limit < frame_size && !link->assets_sending) {
        frame_size = exchange->frame_limit;
    }
    bb3_link_build_frame(link, exchange->tx_frame, frame_size);
}

// The EEPROM

void bb3_sim_eeprom_init(bb3_sim_eeprom_t *eeprom, uint8_t *data, uint32_t size) {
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

bool bb3_sim_eeprom_read(bb3_sim_eeprom_t *eeprom, uint32_t address, void *data, uint32_t size) {
    if (address > eeprom->size || size > eeprom->size - address) {
        return false;
    }
    memcpy(data, eeprom->data + address, size);
    return true;
}

bool bb3_sim_eeprom_write(bb3_sim_eeprom_t *eeprom, uint32_t address, const void *data, uint32_t size) {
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
