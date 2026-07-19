/*
DCP405+ firmware as a dynamic library for the BB3+ simulator.

The scope is to test and debug the comm protocol between BB3+ and DCP405+, so
the protocol part of the STM32 firmware is reused as is (protocol.c - frames
and channel flags, dac_output.c - FIXED/RAMP/WAVEFORM output execution,
assets.c from Core/Src/dcp405), while the hardware (IOEXP, DAC, ADC, SPI, USB,
...) is not emulated: this file only provides what the reused code needs from
the hardware drivers, with a simple model of the power channel (resistive
load), and glues it to the DIB module library interface (bb3p-dib-module.h).

Each transmit() is one SPI frame exchange. As on the real SPI link, the frame
sent to BB3+ was built before the frame from BB3+ was received (the response
to a frame is in the next exchange), BB3+ relies on it, e.g. it ignores the
response to the assets request frame.
*/

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#include "../../Core/Src/dcp405/dcp405.h"

// BB3+ has its own DCP405 module with type 405, so the simulated one gets a
// different type.
#define MODULE_TYPE 10405

// Must match module metadata (U_MAX, I_MAX) and DAC range used by BB3+.
#define U_MAX 40.0f
#define I_MAX 5.0f
#define I_MAX_LOW_RANGE (I_MAX / 100.0f)
#define DAC_MAX 65535

// Monitored values are sent as 24-bit ADC values: 0 .. MON_MAX maps to
// 0 .. U_MAX (voltage) and 0 .. I_MAX (current, in both current ranges).
#define MON_MAX ((1 << 23) - 1)

// Resistive load connected to the output, set to 0 for no load (open circuit).
#define LOAD_OHM 10.0f

// Simulated ADC sample rate
#define ADC_SPS 10000U

// DAC tick period, see DAC_TICK_PERIOD_SEC
#define DAC_TICK_PERIOD_US 200U

////////////////////////////////////////////////////////////////////////////////
// Time

static uint64_t get_tick_us(void) {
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
// Simulated hardware, replaces dcp405.c (OE), dac.c, adc.c and ioexp.c.
//
// State is shared by all the module instances, i.e. only one simulated DCP405+
// is supported.

dcp405_global_vars_t global_vars;

// time up to which the DAC ticks are done
static uint64_t last_update_us;

// ADC samples are "captured" at ADC_SPS since adc_start_us
static uint64_t adc_start_us;

void oe_on(void) {
    global_vars.oe_enabled = true;
}

void oe_off(void) {
    global_vars.oe_enabled = false;
}

void ioexp_update(void) {
}

static int32_t to_mon(float value, float full_scale) {
    float mon = value * MON_MAX / full_scale;
    if (mon < -MON_MAX - 1) {
        return -MON_MAX - 1;
    }
    if (mon > MON_MAX) {
        return MON_MAX;
    }
    return (int32_t)(mon + (mon < 0 ? -0.5f : 0.5f));
}

static uint32_t adc_get_write_seq(void) {
    return (uint32_t)((get_tick_us() - adc_start_us) * ADC_SPS / 1000000U);
}

// Same as in adc.c, but all the captured samples have the current U_mon and
// I_mon values (there is no history of the simulated values).
#define ADC_SAMPLE_RING_SIZE 1024
#define ADC_SAMPLE_READ_MARGIN 32

uint32_t adc_read_samples(uint32_t *seq, uint8_t *out, uint32_t max_samples, uint32_t *skipped) {
    uint32_t write_seq = adc_get_write_seq();

    uint32_t read_seq = *seq;
    if (write_seq - read_seq > ADC_SAMPLE_RING_SIZE - ADC_SAMPLE_READ_MARGIN) {
        uint32_t oldest_seq = write_seq - (ADC_SAMPLE_RING_SIZE - ADC_SAMPLE_READ_MARGIN);
        *skipped += oldest_seq - read_seq;
        read_seq = oldest_seq;
    }

    uint32_t n = write_seq - read_seq;
    if (n > max_samples) {
        n = max_samples;
    }

    // signed 24-bit little endian
    uint8_t sample[ADC_SAMPLE_SIZE];
    memcpy(sample, &global_vars.u_mon, 3);
    memcpy(sample + 3, &global_vars.i_mon, 3);
    for (uint32_t i = 0; i < n; i++) {
        memcpy(out + i * ADC_SAMPLE_SIZE, sample, ADC_SAMPLE_SIZE);
    }

    *seq = read_seq + n;
    return n;
}

// Advances the DAC output (ramps, waveforms) by the DAC ticks that should have
// happened since the last update and updates the measured values.
static void update_model(void) {
    uint64_t now_us = get_tick_us();

    uint64_t elapsed_us = now_us - last_update_us;
    // don't spin for too long if BB3+ didn't talk to us for a while
    if (elapsed_us > 10000000U) {
        elapsed_us = 10000000U;
    }
    uint32_t ticks = (uint32_t)(elapsed_us / DAC_TICK_PERIOD_US);
    last_update_us += (uint64_t)ticks * DAC_TICK_PERIOD_US;

    for (uint32_t i = 0; i < ticks; i++) {
        global_vars.u_dac = dac_compute_u_value();
        global_vars.i_dac = dac_compute_i_value();
    }

    float i_max = global_vars.curr_range ? I_MAX_LOW_RANGE : I_MAX;
    float u_set = global_vars.u_dac * U_MAX / DAC_MAX;
    float i_set = global_vars.i_dac * i_max / DAC_MAX;

    float u_mon = 0;
    float i_mon = 0;

    // no RSENSE_ERR and OVP_FAULT, they are active low
    global_vars.ioexp_inputs_2 = INPUT_RSENSE_ERR | INPUT_PWRGOOD | INPUT_OVP_FAULT;
    global_vars.ioexp_outputs_0 &= ~(OUTPUT_CC_LED_OUT | OUTPUT_CV_LED_OUT);

    if (global_vars.oe_enabled) {
        if (LOAD_OHM > 0 && u_set / LOAD_OHM > i_set) {
            // load wants more current than the limit
            i_mon = i_set;
            u_mon = i_set * LOAD_OHM;
            global_vars.ioexp_outputs_0 |= OUTPUT_CC_LED_OUT;
        } else {
            u_mon = u_set;
            i_mon = LOAD_OHM > 0 ? u_set / LOAD_OHM : 0;
            global_vars.ioexp_outputs_0 |= OUTPUT_CV_LED_OUT;
        }
    }

    global_vars.u_mon = to_mon(u_mon, U_MAX);
    global_vars.i_mon = to_mon(i_mon, I_MAX);
    global_vars.adc_sps_rate = ADC_SPS;
}

////////////////////////////////////////////////////////////////////////////////
// DIB module library

// largest frame supported
#define MAX_FRAME_SIZE 4096

typedef struct {
    // frame to be sent in the next exchange, built in the previous one
    uint8_t tx_frame[MAX_FRAME_SIZE];

    // protocol.c state of the link with the master
    dcp405_link_t link;

    // transfer rate measurement
    uint64_t rate_last_us;
    uint32_t rate_count;
} module_context_t;

static void *create_module_context(void) {
    module_context_t *module_context = (module_context_t *)calloc(1, sizeof(module_context_t));
    if (module_context) {
        uint64_t now_us = get_tick_us();
        module_context->rate_last_us = now_us;
        last_update_us = now_us;
        adc_start_us = now_us;
        memset(&global_vars, 0, sizeof(global_vars));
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

    // same as update_measurements() in dcp405.c
    module_context->rate_count++;
    uint64_t now_us = get_tick_us();
    uint64_t elapsed_us = now_us - module_context->rate_last_us;
    if (elapsed_us >= 1000000U) {
        module_context->link.transfer_rate = (uint32_t)(module_context->rate_count * 1000000U / elapsed_us);
        module_context->rate_last_us = now_us;
        module_context->rate_count = 0;
    }

    // frame built in the previous exchange
    memcpy(out_data, module_context->tx_frame, (size_t)data_length);

    on_frame_received(&module_context->link, in_data, (uint32_t)data_length);

    update_model();

    // build the frame for the next exchange, the rest of the frame after the
    // fields is zero filled (BB3P_FIELD_TAG_NONE), same as in spi.c
    memset(module_context->tx_frame, 0, (size_t)data_length);
    build_frame(&module_context->link, module_context->tx_frame, (uint32_t)data_length);

    return 0;
}

static BB3P_DIBModuleLibrary dib_module_library = {
    MODULE_TYPE,
    "DCP405+ Sim",
    create_module_context,
    destroy_module_context,
    transmit
};

BB3P_DLLEXPORT BB3P_DIBModuleLibrary *BB3P_get_dib_module_library() {
    return &dib_module_library;
}
