/*
 * EEZ BB3+ Basic module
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

/*
    Minimal module for the BB3+ simulator, as a dynamic library
    (bb3-module-library.h, bb3_module_library_t). The comm protocol with BB3+
    (the frames, the assets, the module fields) is handled by the shared
    runtime bb3-module.c, this file provides the module logic:

      - var1 (0 .. 100): set by BB3+, e.g. from the module GUI
      - var2: var1 / 2, computed by the module

    The fields are the global variables of module-basic.eez-project
    with "BB3 module field" set, EEZ Studio generates module_fields.h / module_fields.c
    from them (and module_assets.h / module_assets.c with the module metadata
    and GUI).

    The module has no SCPI commands of its own. It still gives the runtime the
    two SCPI buffers: the runtime answers the runtime commands of BB3+ through
    them (the channels, none here, and the status).

    BB3+ calls transmit() for each exchange of frames, so that function does what
    the main loop of a real module does. As over SPI, the module sends the frame
    it built in the previous exchange, before it sees the received one: the reply
    to a request (e.g. the assets) comes in the next exchange.
*/

#include <stdint.h>
#include <string.h>

#include <bb3-module.h>
#include <bb3-module-sim.h>

#include "module_assets.h"
#include "module_fields.h"

// one library is one module, so the state can be global
static struct {
    // the storage for the change detection of the fields
    BB3_FIELDS_STORAGE(module_fields_t, MODULE_NUM_FIELDS) fields_storage;

    // the requests and the responses of the runtime commands, no channels
    uint8_t scpi_request_buffer[BB3_SCPI_RUNTIME_MESSAGE_SIZE(0)];
    uint8_t scpi_response_buffer[BB3_SCPI_RUNTIME_MESSAGE_SIZE(0)];
} module;

// the link with BB3+, and the frame to be sent in the next exchange, built in
// the previous one
static struct {
    bb3_sim_exchange_t exchange;
    bb3_link_t link;
    uint8_t field_versions[MODULE_NUM_FIELDS];
} sim_link;

////////////////////////////////////////////////////////////////////////////////
// Module logic

static uint32_t tick_ms(void) {
    return (uint32_t)(bb3_sim_time_us() / 1000U);
}

// A field received from BB3+, already clamped to its declared range. Returning
// true stores the value in module_fields. var2 is computed by the module, a
// value received for it is not stored.
static bool on_field_set(uint16_t index, bb3_field_value_t *value) {
    (void)value;
    return index != MODULE_FIELD_VAR2;
}

// The fields the module computes, before the runtime compares the fields with
// the values sent: it sends the changes of var2 to BB3+.
static void update_fields(void) {
    module_fields.var2 = module_fields.var1 * 0.5f;
}

static const bb3_callbacks_t callbacks = {
    .tick_ms = tick_ms,
    .on_field_set = on_field_set,
    .update_fields = update_fields,
};

////////////////////////////////////////////////////////////////////////////////
// Module library

// The Basic module has no simulated hardware: it needs neither the board nor the slot.
static bool init(const bb3_sim_board_t *board, int slot_index) {
    (void)board;
    (void)slot_index;

    memset(&module, 0, sizeof(module));
    memset(&sim_link, 0, sizeof(sim_link));

    const bb3_config_t config = {
        .callbacks = &callbacks,
        MODULE_PROJECT_CONFIG(module.fields_storage),
        .scpi_request = module.scpi_request_buffer,
        .scpi_response = module.scpi_response_buffer,
        .scpi_max_message_size = sizeof(module.scpi_request_buffer),
    };
    if (!bb3_init(&config)) {
        return false;
    }
    bb3_link_init(&sim_link.link, sim_link.field_versions, MODULE_NUM_FIELDS, NULL, 0);

    return true;
}

static int transmit(const uint8_t *in_data, uint8_t *out_data, int data_length) {
    // out_data gets the frame built in the previous exchange (empty in the
    // first one), the runtime gets in_data
    if (!bb3_sim_receive(&sim_link.exchange, &sim_link.link, in_data, out_data, data_length)) {
        return -1;
    }

    // a module with a main loop would run it here, the runtime executes a
    // received SCPI request
    bb3_tick();

    // the frame for the next exchange
    bb3_sim_build(&sim_link.exchange, &sim_link.link, data_length);
    return 0;
}

static bb3_module_library_t module_library = {
    .module_type = MODULE_INFO_TYPE,
    .name = "Basic",
    .init = init,
    .transmit = transmit
};

BB3_DLLEXPORT bb3_module_library_t *bb3_get_module_library() {
    return &module_library;
}
