#include <stdint.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#include "cmsis_os2.h"

#include "../../../bb3p-dib-module.h"

#include "assets.h"

// field header: uint16_t tag followed by uint32_t length
#define FIELD_HEADER_SIZE (sizeof(uint16_t) + sizeof(uint32_t))

typedef struct {
    char *total_data;
    size_t total_data_len;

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
    int frame_pos;
    int frame_open; // owned by the module thread

    float var1;
    float var2;
} module_context_t;

void addData(module_context_t *module_context, const char* data, size_t len) {
    if (module_context->total_data == NULL) {
        module_context->total_data = (char*)malloc(len);
    } else {
        module_context->total_data = (char*)realloc((void*)module_context->total_data, module_context->total_data_len + len);
    }
    memcpy(module_context->total_data + module_context->total_data_len, data, len);
    module_context->total_data_len += len;
}

/*
*/

// Waits until transmit() provides the next frame. Returns 0 if the module is
// being destroyed.
static int wait_frame(module_context_t *module_context) {
    osSemaphoreAcquire(module_context->frame_ready, osWaitForever);
    if (module_context->stop) return 0;
    module_context->frame_pos = 0;
    module_context->frame_open = 1;
    return 1;
}

// Hands the current frame back to transmit(), zero filling the unused rest.
static void complete_frame(module_context_t *module_context) {
    memset(module_context->frame_out + module_context->frame_pos, 0,
        module_context->frame_length - module_context->frame_pos);
    module_context->frame_open = 0;
    osSemaphoreRelease(module_context->frame_done);
}

// Sends data spanning as many frames as needed. The last frame stays open,
// so subsequent sends continue in it; call complete_frame() to send it off.
// Returns 0 if the module is being destroyed.
static int send_data(module_context_t *module_context, const void *data, size_t len) {
    const uint8_t *src = (const uint8_t *)data;
    while (len > 0) {
        if (!module_context->frame_open && !wait_frame(module_context)) return 0;

        size_t available = (size_t)(module_context->frame_length - module_context->frame_pos);
        size_t n = len < available ? len : available;
        memcpy(module_context->frame_out + module_context->frame_pos, src, n);
        module_context->frame_pos += (int)n;
        src += n;
        len -= n;

        if (module_context->frame_pos == module_context->frame_length) {
            complete_frame(module_context);
        }
    }
    return 1;
}

// Sends the assets field (tag, length, data) and completes the last frame.
// Returns 0 if the module is being destroyed.
static int send_assets(module_context_t *module_context) {
    uint16_t tag = BB3P_FIELD_TAG_ASSETS;
    uint32_t assets_length = sizeof(assets);
    if (!send_data(module_context, &tag, sizeof(tag)) ||
        !send_data(module_context, &assets_length, sizeof(assets_length)) ||
        !send_data(module_context, assets, sizeof(assets))) {
        return 0;
    }
    if (module_context->frame_open) complete_frame(module_context);
    return 1;
}

// Looks for DIB_SYNC in the received frame. Returns 1, and its sequence number
// in *seq, if found.
static int on_frame_received(module_context_t *module_context, uint32_t now, int *dib_sync, uint32_t *dib_sync_seq) {
    const uint8_t *frame = module_context->frame_in;
    uint32_t frame_length = (uint32_t)module_context->frame_length;
    int assets_requested = 0;

    uint32_t pos = 0;
    while (pos + FIELD_HEADER_SIZE <= frame_length) {
        uint16_t tag;
        uint32_t length;
        memcpy(&tag, frame + pos, sizeof(tag));
        memcpy(&length, frame + pos + sizeof(tag), sizeof(length));

        if (tag == BB3P_FIELD_TAG_NONE) {
            break;
        }

        pos += FIELD_HEADER_SIZE;

        if (length > frame_length - pos) {
            break;
        }

        if (tag == BB3P_FIELD_TAG_ASSETS) {
            assets_requested = 1;
        } else if (tag == BB3P_FIELD_TAG_DIB_SYNC && length == sizeof(uint32_t)) {
            *dib_sync = 1;
            memcpy(dib_sync_seq, frame + pos, sizeof(uint32_t));
        } else if (tag == BB3P_CUSTOM_FIELD_TAG_VAR1) {
            memcpy(&module_context->var1, frame + pos, sizeof(module_context->var1));

            module_context->var2 = module_context->var1 * 0.5f;
        }

        pos += length;
    }

    return assets_requested;
}

static void put_dib_sync_ack(module_context_t *module_context, uint32_t seq) {
    uint16_t tag = BB3P_FIELD_TAG_DIB_SYNC_ACK;
    uint32_t length = sizeof(seq);
    if (module_context->frame_pos + FIELD_HEADER_SIZE + length > (uint32_t)module_context->frame_length) {
        return;
    }

    uint8_t *p = module_context->frame_out + module_context->frame_pos;
    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &length, sizeof(length));
    p += sizeof(length);
    memcpy(p, &seq, sizeof(seq));

    module_context->frame_pos += (int)(FIELD_HEADER_SIZE + length);
}

static void put_field(module_context_t *module_context, uint16_t tag, const void *value, uint32_t value_length) {
    if (module_context->frame_pos + FIELD_HEADER_SIZE + value_length > (uint32_t)module_context->frame_length) {
        return;
    }

    uint8_t *p = module_context->frame_out + module_context->frame_pos;
    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &value_length, sizeof(value_length));
    p += sizeof(value_length);
    memcpy(p, value, value_length);

    module_context->frame_pos += (int)(FIELD_HEADER_SIZE + value_length);
}
    
static void module_thread(void *argument) {
    module_context_t *module_context = (module_context_t *)argument;

    while (wait_frame(module_context)) {
        uint32_t now = osKernelGetTickCount();

        int dib_sync = 0;
        uint32_t dib_sync_seq = 0;
        int assets_requested = on_frame_received(module_context, now, &dib_sync, &dib_sync_seq);

        if (!assets_requested) {
            put_field(module_context, BB3P_CUSTOM_FIELD_TAG_VAR2, &module_context->var2, sizeof(module_context->var2));
        }

        if (dib_sync) {
            put_dib_sync_ack(module_context, dib_sync_seq);
        }

        complete_frame(module_context);

        if (assets_requested && !send_assets(module_context)) {
            return;
        }
    }
}

static void *create_module_context() {
    module_context_t *module_context = (module_context_t *)calloc(1, sizeof(module_context_t));

    module_context->total_data = NULL;
    module_context->total_data_len = 0;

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
static int transmit(void *module_context_, uint8_t* in_data, uint8_t* out_data, int data_length) {
    module_context_t *module_context = (module_context_t *)module_context_;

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
