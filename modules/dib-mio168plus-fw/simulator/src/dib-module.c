/*
MIO168+ firmware as a dynamic library for the BB3+ simulator.

The scope is to test and debug the comm protocol between BB3+ and MIO168+, so
the protocol part of the STM32 firmware is reused as is (protocol.c, assets.c
from Core/Src/mio168), while the hardware (ADC, DIN, SPI, USB, ...) is not
emulated: this file only provides the few functions protocol.c needs from the
hardware drivers, with made up values, and glues protocol.c to the DIB module
library interface (bb3p-dib-module.h).

Each transmit() is one SPI frame exchange. As on the real SPI link, the frame
sent to BB3+ was built before the frame from BB3+ was received (the response
to a frame is in the next exchange), BB3+ relies on it, e.g. it ignores the
response to the assets request frame.
*/

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#include "../../Core/Src/mio168/mio168.h"
#include "../../Core/Src/mio168/dib_scpi.h"

// BB3+ has its own MIO168 module with type 168, so the simulated one gets a
// different type.
#define MODULE_TYPE 10168

////////////////////////////////////////////////////////////////////////////////
// Time

static uint32_t get_tick_ms(void) {
#ifdef _WIN32
    return (uint32_t)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000U + ts.tv_nsec / 1000000U);
#endif
}

////////////////////////////////////////////////////////////////////////////////
// Simulated hardware, replaces afe3/adc.c and din.c.
//
// State is shared by all the module instances, i.e. only one simulated MIO168+
// is supported.

#define NUM_CHANNELS 4
#define RANGE_NOT_SET 0xFF

// Full scale of each range, keep in sync with channel_ranges in afe3/adc.c.
// Zero ends the list of the ranges.
static const float full_scale[NUM_CHANNELS][4] = {
    { 66.655f,  580.94f, 0, 0 },    // AIN1
    { 1.4634f,  13.303f, 0, 0 },    // AIN2
    { 2.4f,     48.0f,   240.0f, 0 }, // AIN3
    { 0.07272f, 12.0f,   240.0f, 0 }, // AIN4
};

float ain1_value;
float ain2_value;
float ain3_value;
float ain4_value;

static uint8_t channel_range[NUM_CHANNELS] = { RANGE_NOT_SET, RANGE_NOT_SET, RANGE_NOT_SET, RANGE_NOT_SET };
static uint8_t din_state;
static uint8_t dout_state;

bool adc_set_range(uint8_t channel, uint8_t range) {
    if (channel >= NUM_CHANNELS || range >= 4 || full_scale[channel][range] == 0) {
        return false;
    }
    channel_range[channel] = range;
    return true;
}

uint8_t adc_get_range(uint8_t channel) {
    return channel < NUM_CHANNELS ? channel_range[channel] : RANGE_NOT_SET;
}

uint8_t adc_get_num_ranges(uint8_t channel) {
    uint8_t n = 0;
    if (channel < NUM_CHANNELS) {
        while (n < 4 && full_scale[channel][n] != 0) {
            n++;
        }
    }
    return n;
}

// the simulated inputs are not averaged, only the window size is stored
static uint32_t average_size[NUM_CHANNELS] = { 16, 16, 16, 16 };

bool adc_set_average_size(uint8_t channel, uint32_t size) {
    if (channel >= NUM_CHANNELS || size < 1 || size > ADC_MOVING_AVERAGE_MAX_SIZE) {
        return false;
    }
    average_size[channel] = size;
    return true;
}

uint32_t adc_get_average_size(uint8_t channel) {
    return channel < NUM_CHANNELS ? average_size[channel] : 0;
}

bool read_din(uint8_t *state) {
    *state = din_state;
    return true;
}

// replaces dout.c
bool write_dout(uint8_t state) {
    dout_state = state;
    return true;
}

uint8_t get_dout(void) {
    return dout_state;
}

// Made up inputs: AINx is a sine wave of 0.2 * x Hz with the amplitude of a
// half of the selected range, DIN is a binary counter incremented at 2 Hz.
static void update_inputs(uint32_t now) {
    float *ain_values[NUM_CHANNELS] = { &ain1_value, &ain2_value, &ain3_value, &ain4_value };
    for (int i = 0; i < NUM_CHANNELS; i++) {
        uint8_t range = channel_range[i] == RANGE_NOT_SET ? 0 : channel_range[i];
        double t = (now % 100000U) / 1000.0;
        *ain_values[i] = (float)(0.5 * full_scale[i][range] * sin(2.0 * 3.14159265358979323846 * 0.2 * (i + 1) * t));
    }

    din_state = (uint8_t)(now / 500U);
}

////////////////////////////////////////////////////////////////////////////////
// DIB module library

// largest frame supported
#define MAX_FRAME_SIZE 4096

typedef struct {
    // frame to be sent in the next exchange, built in the previous one
    uint8_t tx_frame[MAX_FRAME_SIZE];

    // protocol.c state of the link with the master
    mio168_link_t link;

    // transfer rate measurement
    uint32_t rate_last_tick;
    uint32_t rate_count;
} module_context_t;

static void *create_module_context(void) {
    module_context_t *module_context = (module_context_t *)calloc(1, sizeof(module_context_t));
    if (module_context) {
        module_context->rate_last_tick = get_tick_ms();
    }

    // same as in mio168_init()
    dib_scpi_init();
    for (uint8_t channel = 0; channel < NUM_CHANNELS; channel++) {
        adc_set_range(channel, 0);
    }
    return module_context;
}

static void destroy_module_context(void *module_context) {
    free(module_context);
}

static int transmit(void *module_context_, uint8_t *in_data, uint8_t *out_data, int data_length) {
    module_context_t *module_context = (module_context_t *)module_context_;

    if (data_length <= 0 || data_length > MAX_FRAME_SIZE) {
        return -1;
    }

    uint32_t now = get_tick_ms();

    // same as update_measurements() in mio168.c
    module_context->rate_count++;
    uint32_t elapsed = now - module_context->rate_last_tick;
    if (elapsed >= 1000) {
        module_context->link.transfer_rate = module_context->rate_count * 1000U / elapsed;
        module_context->rate_last_tick = now;
        module_context->rate_count = 0;
    }

    update_inputs(now);

    // frame built in the previous exchange
    memcpy(out_data, module_context->tx_frame, (size_t)data_length);

    on_frame_received(&module_context->link, in_data, (uint32_t)data_length);

    // same as in mio168_tick(), the response goes in the next frame
    dib_scpi_poll();

    // build the frame for the next exchange, the rest of the frame after the
    // fields is zero filled (BB3P_FIELD_TAG_NONE), same as in spi.c
    memset(module_context->tx_frame, 0, (size_t)data_length);
    build_frame(&module_context->link, module_context->tx_frame, (uint32_t)data_length);

    return 0;
}

static BB3P_DIBModuleLibrary dib_module_library = {
    MODULE_TYPE,
    "MIO168+ Sim",
    create_module_context,
    destroy_module_context,
    transmit
};

BB3P_DLLEXPORT BB3P_DIBModuleLibrary *BB3P_get_dib_module_library() {
    return &dib_module_library;
}
