/*
    Minimal DIB module for the BB3+ simulator, as a dynamic library
    (bb3p-dib-module.h, BB3P_DIBModuleLibrary). The comm protocol with BB3+
    (the frames, the assets, the custom fields) is handled by the shared
    runtime bb3p-dib-link.h, this file provides the module logic:

      - var1 (input field, 0 .. 100): set by BB3+, e.g. from the module GUI
      - var2 (output field): var1 / 2, computed by the module

    The fields are the global variables of dib-module-custom1.eez-project
    with "DIB field" set, EEZ Studio generates dib_fields.h / dib_fields.c
    from them (and assets.h / assets.c with the module metadata and GUI).

    The module runs in its own thread (cmsis_os2.h, as the firmware of a real
    module would run in its main loop): transmit() lends the frame buffers to
    the thread for one exchange. As over SPI, the module sends the frame it
    built in the previous exchange, before it sees the received one: the
    reply to a request (e.g. the assets) comes in the next exchange.
*/

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "cmsis_os2.h"

#include "assets.h"
#include "dib_fields.h"

// this module has no SCPI commands (no dib_scpi.h)
#define BB3P_LINK_WITHOUT_SCPI
#include "../../../bb3p-dib-link.h"

// largest frame supported
#define MAX_FRAME_SIZE 4096

typedef struct {
    // frame to be sent in the next exchange, built in the previous one
    uint8_t tx_frame[MAX_FRAME_SIZE];

    // Module thread and its synchronization with the caller of transmit().
    // Each transmit() call lends its buffers to the module thread for one
    // frame: frame_ready is released by transmit() when a frame is available,
    // frame_done is released by the module thread when it is finished with it.
    osThreadId_t thread;
    osSemaphoreId_t frame_ready;
    osSemaphoreId_t frame_done;
    volatile int stop;

    uint8_t *frame_in;
    uint8_t *frame_out;
    int frame_length;

    // the link with BB3+ (bb3p-dib-link.h)
    bb3p_link_t link;
} module_context_t;

////////////////////////////////////////////////////////////////////////////////
// Module logic

static uint32_t tick_ms(void) {
    return osKernelGetTickCount();
}

// An input field received from BB3+, already clamped to its declared range:
// the module applies it (here var2 follows var1). Returning true stores the
// value in dib_fields, the runtime sends the changes of var2 to BB3+.
static bool on_field_set(uint16_t index, bb3p_field_value_t *value) {
    if (index == DIB_FIELD_VAR1) {
        dib_fields.var2 = value->f * 0.5f;
    }
    return true;
}

static const bb3p_link_callbacks_t callbacks = {
    .tick_ms = tick_ms,
    .on_field_set = on_field_set,
};

////////////////////////////////////////////////////////////////////////////////
// Module thread

// Waits until transmit() provides the next frame. Returns 0 if the module is
// being destroyed.
static int wait_frame(module_context_t *module_context) {
    osSemaphoreAcquire(module_context->frame_ready, osWaitForever);
    return !module_context->stop;
}

static void module_thread(void *argument) {
    module_context_t *module_context = (module_context_t *)argument;

    while (wait_frame(module_context)) {
        uint32_t frame_length = (uint32_t)module_context->frame_length;

        // frame built in the previous exchange (empty in the first one)
        memcpy(module_context->frame_out, module_context->tx_frame, frame_length);

        bb3p_on_frame_received(&module_context->link, module_context->frame_in, frame_length);

        // the frame for the next exchange, the rest of the frame after the
        // fields is zero filled (BB3P_FIELD_TAG_NONE)
        uint32_t length = bb3p_build_frame(&module_context->link, module_context->tx_frame, frame_length);
        memset(module_context->tx_frame + length, 0, frame_length - length);

        osSemaphoreRelease(module_context->frame_done);
    }
}

////////////////////////////////////////////////////////////////////////////////
// DIB module library

static void *create_module_context(void) {
    module_context_t *module_context = (module_context_t *)calloc(1, sizeof(module_context_t));

    bb3p_link_init(&callbacks, assets, sizeof(assets));

    module_context->frame_ready = osSemaphoreNew(1, 0, NULL);
    module_context->frame_done = osSemaphoreNew(1, 0, NULL);

    osThreadAttr_t thread_attr = { 0 };
    thread_attr.name = "custom1";
    thread_attr.attr_bits = osThreadJoinable;
    module_context->thread = osThreadNew(module_thread, module_context, &thread_attr);

    return module_context;
}

static void destroy_module_context(void *module_context_) {
    module_context_t *module_context = (module_context_t *)module_context_;

    module_context->stop = 1;
    osSemaphoreRelease(module_context->frame_ready);
    osThreadJoin(module_context->thread);

    osSemaphoreDelete(module_context->frame_done);
    osSemaphoreDelete(module_context->frame_ready);

    free(module_context);
}

// Lends the given buffers to the module thread for one frame and waits until
// the thread has filled out_data.
static int transmit(void *module_context_, uint8_t *in_data, uint8_t *out_data, int data_length) {
    module_context_t *module_context = (module_context_t *)module_context_;

    if (data_length <= 0 || data_length > MAX_FRAME_SIZE) {
        return -1;
    }

    module_context->frame_in = in_data;
    module_context->frame_out = out_data;
    module_context->frame_length = data_length;
    osSemaphoreRelease(module_context->frame_ready);
    osSemaphoreAcquire(module_context->frame_done, osWaitForever);
    return 0;
}

#define MODULE_TYPE 9999

static BB3P_DIBModuleLibrary dib_module_library = {
    .module_type = MODULE_TYPE,
    .name = "Custom 1",
    .create_module_context = create_module_context,
    .destroy_module_context = destroy_module_context,
    .transmit = transmit
};

BB3P_DLLEXPORT BB3P_DIBModuleLibrary *BB3P_get_dib_module_library() {
    return &dib_module_library;
}

// the runtime, compiled with this file
#include "../../../bb3p-dib-link.c"
