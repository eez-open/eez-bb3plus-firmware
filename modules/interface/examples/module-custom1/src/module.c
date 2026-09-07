/*
    Minimal module for the BB3+ simulator, as a dynamic library
    (bb3-module.h, BB3_ModuleLibrary). The comm protocol with BB3+
    (the frames, the assets, the custom fields) is handled by the shared
    runtime bb3-module.c, this file provides the module logic:

      - var1 (input field, 0 .. 100): set by BB3+, e.g. from the module GUI
      - var2 (output field): var1 / 2, computed by the module

    The fields are the global variables of module-custom1.eez-project
    with "module field" set, EEZ Studio generates module_fields.h / module_fields.c
    from them (and module_assets.h / module_assets.c with the module metadata
    and GUI).

    BB3+ calls transmit() for each exchange of frames, so that function does what
    the main loop of a real module does. As over SPI, the module sends the frame
    it built in the previous exchange, before it sees the received one: the reply
    to a request (e.g. the assets) comes in the next exchange.
*/

#include <stdint.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#include "module_assets.h"
#include "module_fields.h"

// this module has no SCPI commands (no module_scpi.h)
#define BB3_LINK_WITHOUT_SCPI
#include <bb3-module.h>

// largest frame supported
#define MAX_FRAME_SIZE 4096

// one library is one module, so the state can be global
static struct {
    // frame to be sent in the next exchange, built in the previous one
    uint8_t tx_frame[MAX_FRAME_SIZE];

    // the link with BB3+
    bb3_link_t link;
} module;

////////////////////////////////////////////////////////////////////////////////
// Module logic

static uint32_t tick_ms(void) {
#ifdef _WIN32
    return GetTickCount();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000U + ts.tv_nsec / 1000000U);
#endif
}

// An input field received from BB3+, already clamped to its declared range:
// the module applies it (here var2 follows var1). Returning true stores the
// value in module_fields, the runtime sends the changes of var2 to BB3+.
static bool on_field_set(uint16_t index, bb3_field_value_t *value) {
    if (index == MODULE_FIELD_VAR1) {
        module_fields.var2 = value->f * 0.5f;
    }
    return true;
}

static const bb3_link_callbacks_t callbacks = {
    .tick_ms = tick_ms,
    .on_field_set = on_field_set,
};

////////////////////////////////////////////////////////////////////////////////
// Module library

static void *create_module_context(void) {
    memset(&module, 0, sizeof(module));

    bb3_link_init(&callbacks, assets, sizeof(assets));

    return &module;
}

static void destroy_module_context(void *module_context) {
    (void)module_context;
}

static int transmit(void *module_context, uint8_t *in_data, uint8_t *out_data, int data_length) {
    (void)module_context;

    if (data_length <= 0 || data_length > MAX_FRAME_SIZE) {
        return -1;
    }

    // frame built in the previous exchange (empty in the first one)
    memcpy(out_data, module.tx_frame, (size_t)data_length);

    bb3_on_frame_received(&module.link, in_data, (uint32_t)data_length);

    // the frame for the next exchange, the rest of the frame after the fields
    // is zero filled (BB3_FIELD_TAG_NONE)
    memset(module.tx_frame, 0, (size_t)data_length);
    bb3_build_frame(&module.link, module.tx_frame, (uint32_t)data_length);

    return 0;
}

#define MODULE_TYPE 9999

static BB3_ModuleLibrary module_library = {
    .module_type = MODULE_TYPE,
    .name = "Custom 1",
    .create_module_context = create_module_context,
    .destroy_module_context = destroy_module_context,
    .transmit = transmit
};

BB3_DLLEXPORT BB3_ModuleLibrary *BB3_get_module_library() {
    return &module_library;
}

// the runtime, compiled with this file
#include <bb3-module.c>
