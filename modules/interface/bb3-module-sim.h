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
// simulator build: compile bb3-module-sim.c into the library.

#include <stdbool.h>
#include <stdint.h>

#include <bb3-module.h>
#include <bb3-module-library.h>

#ifdef __cplusplus
extern "C" {
#endif

// The size of the frames of the simulator,
// the largest frame bb3_module_library_t.transmit gets.
#define BB3_SIM_FRAME_SIZE 4096

////////////////////////////////////////////////////////////////////////////////
// Time

// Microseconds of a monotonic clock, from any start.
uint64_t bb3_sim_time_us(void);

////////////////////////////////////////////////////////////////////////////////
// The module instance: the slot, the simulated mainboard and the name of the
// instance. The init function of bb3_module_library_t calls
// bb3_sim_instance_init first.

// The simulated mainboard (bb3_sim_board_t) and the slot of this instance (0
// is slot 1). bb3_sim_board is NULL where there is no board (the web
// simulator): then the module keeps its own model.
extern const bb3_sim_board_t *bb3_sim_board;
extern int bb3_sim_slot_index;

// The name of this instance: the name of the module in file names and the
// slot, e.g. "dcp405plus-slot2". The module in each slot has its own EEPROM
// file, serial number and test settings, also after a restart with other
// modules in the other slots.
#define BB3_SIM_INSTANCE_NAME_SIZE 64
extern char bb3_sim_instance_name[BB3_SIM_INSTANCE_NAME_SIZE];

// The arguments of init (bb3_module_library_t) and the name of the module in
// file names, e.g. "dcp405plus".
void bb3_sim_instance_init(const char *module_name, const bb3_sim_board_t *board, int slot_index);

// A unique device ID for the get_unique_id callback (bb3_callbacks_t): 3 words
// made from the instance name, so the module in each slot has its own.
void bb3_sim_get_unique_id(uint32_t words[3]);

// A test setting of the module: the number in the environment variable with
// the instance name as the prefix, else with the module name, 0 if neither is
// set. The name is in upper case, with '_' for the characters other than
// letters and digits. E.g. for the suffix "_U_OFFSET":
// DCP405PLUS_SLOT2_U_OFFSET for the DCP405+ in slot 2, DCP405PLUS_U_OFFSET for
// the DCP405+ in any slot.
double bb3_sim_get_env_number(const char *suffix);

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
bool bb3_sim_receive(bb3_sim_exchange_t *exchange, bb3_link_t *link, const uint8_t *in_data, uint8_t *out_data, int data_length);

// The last part of transmit, after the main loop: builds the frame of the next
// exchange, the rest of the frame is zero (BB3_RECORD_TAG_NONE).
void bb3_sim_build(bb3_sim_exchange_t *exchange, bb3_link_t *link, int data_length);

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
void bb3_sim_eeprom_init(bb3_sim_eeprom_t *eeprom, uint8_t *data, uint32_t size);

bool bb3_sim_eeprom_read(bb3_sim_eeprom_t *eeprom, uint32_t address, void *data, uint32_t size);

// Writes the whole EEPROM to the file.
bool bb3_sim_eeprom_write(bb3_sim_eeprom_t *eeprom, uint32_t address, const void *data, uint32_t size);

#ifdef __cplusplus
}
#endif

#endif // BB3_MODULE_SIM_H
