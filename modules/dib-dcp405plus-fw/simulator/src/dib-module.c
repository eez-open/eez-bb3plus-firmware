/*
DCP405+ firmware as a dynamic library for the BB3+ simulator.

The part of the STM32 firmware that doesn't depend on the STM32 HAL is reused
as is (Core/Src/dcp405: protocol.c - frames, channel.c - the power channel
core, cal.c - calibration, scpi.c and dib_scpi.c - SCPI commands,
dac_output.c - FIXED/RAMP/WAVEFORM output execution, assets.c), while the
hardware (IOEXP, DAC, ADC, EEPROM, SPI, USB, ...) is replaced by this file: the
hw_... functions of channel.h with a simple model of the power stage
(resistive load), glued to the DIB module library interface
(bb3p-dib-module.h).

Each transmit() is one SPI frame exchange. As on the real SPI link, the frame
sent to BB3+ was built before the frame from BB3+ was received (the response
to a frame is in the next exchange), BB3+ relies on it, e.g. it ignores the
response to the assets request frame.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#include "../../Core/Src/dcp405/dcp405.h"
#include "../../Core/Src/dcp405/channel.h"
#include "../../Core/Src/dcp405/dib_scpi.h"

// BB3+ has its own DCP405 module with type 405, so the simulated one gets a
// different type.
#define MODULE_TYPE 10405

// Resistive load connected to the output, set to 0 for no load (open circuit).
#define LOAD_OHM 10.0f

// Simulated ADC sample rate
#define ADC_SPS 10000U

// DAC tick period, see DAC_TICK_PERIOD_SEC
#define DAC_TICK_PERIOD_US 200U

#define DAC_MAX 65535.0f

// Monitored values are sent as 24-bit ADC values (BB3P_FIELD_TAG_POWER_ADC_VALUES)
#define MON_MAX ((1 << 23) - 1)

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

static uint64_t start_us;

uint32_t hw_tick_ms(void) {
    return (uint32_t)((get_tick_us() - start_us) / 1000U);
}

uint32_t hw_tick_us(void) {
    return (uint32_t)(get_tick_us() - start_us);
}

////////////////////////////////////////////////////////////////////////////////
// Simulated hardware
//
// State is shared by all the module instances, i.e. only one simulated DCP405+
// is supported.

dcp405_global_vars_t global_vars;

static struct {
    bool output_enabled;
    uint8_t current_range;
    bool ovp_enabled;
    bool remote_sense;
    bool remote_programming;

    // power stage output
    float u_out;
    float i_out;
    bool cc;
    bool cv;
} hw;

// time up to which the DAC ticks are done
static uint64_t last_update_us;

// ADC samples are "captured" at ADC_SPS since adc_start_us
static uint64_t adc_start_us;
static uint32_t mon_read_seq;

void hw_set_u_dac(uint16_t value) {
    BB3P_OutputValue command;
    memset(&command, 0, sizeof(command));
    command.mode = BB3P_OUTPUT_VALUE_MODE_FIXED;
    command.fixed.value_dac = value;
    dac_apply_u_command(&command);
}

void hw_set_i_dac(uint16_t value) {
    BB3P_OutputValue command;
    memset(&command, 0, sizeof(command));
    command.mode = BB3P_OUTPUT_VALUE_MODE_FIXED;
    command.fixed.value_dac = value;
    dac_apply_i_command(&command);
}

void hw_set_output_enable(bool enable) {
    hw.output_enabled = enable;
}

void hw_set_current_range(uint8_t range) {
    hw.current_range = range;
}

void hw_set_ovp_enable(bool enable) {
    hw.ovp_enabled = enable;
}

void hw_set_remote_sense(bool enable) {
    hw.remote_sense = enable;
}

void hw_set_remote_programming(bool enable) {
    hw.remote_programming = enable;
}

bool hw_is_cc_active(void) {
    return hw.cc;
}

bool hw_is_cv_active(void) {
    return hw.cv;
}

bool hw_is_power_good(void) {
    return true;
}

bool hw_is_rsense_error(void) {
    return false;
}

bool hw_is_ovp_fault(void) {
    return false;
}

static float range_max(uint8_t range) {
    return range == CH_CURRENT_RANGE_LOW ? ch_params.I_LOW_RANGE_MAX : ch_params.I_MAX;
}

static uint32_t adc_get_write_seq(void) {
    return (uint32_t)((get_tick_us() - adc_start_us) * ADC_SPS / 1000000U);
}

bool hw_read_mon(float *u_mon, float *i_mon) {
    uint32_t seq = adc_get_write_seq();
    if (seq == mon_read_seq) {
        return false;
    }
    mon_read_seq = seq;
    *u_mon = hw.u_out / ch_params.U_MAX;
    *i_mon = hw.i_out / range_max(hw.current_range);
    return true;
}

bool hw_read_temperature(float *temperature) {
    *temperature = 25.0f;
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// EEPROM: kept in the file dcp405plus-eeprom.bin in the current directory
// (the BB3+ simulator directory)

#define EEPROM_FILE_NAME "dcp405plus-eeprom.bin"

static uint8_t eeprom_data[HW_EEPROM_SIZE];
static bool eeprom_loaded;

static void eeprom_load(void) {
    if (eeprom_loaded) {
        return;
    }
    eeprom_loaded = true;
    // erased EEPROM is all ones
    memset(eeprom_data, 0xFF, sizeof(eeprom_data));
    FILE *fp = fopen(EEPROM_FILE_NAME, "rb");
    if (fp) {
        size_t n = fread(eeprom_data, 1, sizeof(eeprom_data), fp);
        (void)n;
        fclose(fp);
    }
}

bool hw_eeprom_read(uint16_t address, void *data, uint16_t size) {
    if ((uint32_t)address + size > HW_EEPROM_SIZE) {
        return false;
    }
    eeprom_load();
    memcpy(data, eeprom_data + address, size);
    return true;
}

bool hw_eeprom_write(uint16_t address, const void *data, uint16_t size) {
    if ((uint32_t)address + size > HW_EEPROM_SIZE) {
        return false;
    }
    eeprom_load();
    memcpy(eeprom_data + address, data, size);
    FILE *fp = fopen(EEPROM_FILE_NAME, "wb");
    if (!fp) {
        return false;
    }
    size_t n = fwrite(eeprom_data, 1, sizeof(eeprom_data), fp);
    fclose(fp);
    return n == sizeof(eeprom_data);
}

////////////////////////////////////////////////////////////////////////////////
// ADC samples (BB3P_FIELD_TAG_POWER_ADC_VALUES), same as in adc.c, but all
// the captured samples have the current U_mon and I_mon values (there is no
// history of the simulated values).

#define ADC_SAMPLE_RING_SIZE 1024
#define ADC_SAMPLE_READ_MARGIN 32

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
    int32_t u_mon = to_mon(hw.u_out, ch_params.U_MAX);
    int32_t i_mon = to_mon(hw.i_out, range_max(hw.current_range));
    uint8_t sample[ADC_SAMPLE_SIZE];
    memcpy(sample, &u_mon, 3);
    memcpy(sample + 3, &i_mon, 3);
    for (uint32_t i = 0; i < n; i++) {
        memcpy(out + i * ADC_SAMPLE_SIZE, sample, ADC_SAMPLE_SIZE);
    }

    *seq = read_seq + n;
    return n;
}

////////////////////////////////////////////////////////////////////////////////
// Power stage model

// Advances the DAC output (ramps, waveforms) by the DAC ticks that should have
// happened since the last update and updates the output of the power stage.
static void update_model(void) {
    uint64_t now_us = get_tick_us();

    uint64_t elapsed_us = now_us - last_update_us;
    // don't spin for too long if BB3+ didn't talk to us for a while
    if (elapsed_us > 10000000U) {
        last_update_us = now_us - 10000000U;
        elapsed_us = 10000000U;
    }
    uint32_t ticks = (uint32_t)(elapsed_us / DAC_TICK_PERIOD_US);
    last_update_us += (uint64_t)ticks * DAC_TICK_PERIOD_US;

    for (uint32_t i = 0; i < ticks; i++) {
        global_vars.u_dac = dac_compute_u_value();
        global_vars.i_dac = dac_compute_i_value();
    }

    float u_set = global_vars.u_dac * ch_params.U_MAX / DAC_MAX;
    float i_set = global_vars.i_dac * range_max(hw.current_range) / DAC_MAX;

    hw.u_out = 0;
    hw.i_out = 0;
    hw.cc = false;
    hw.cv = false;

    if (hw.output_enabled) {
        if (LOAD_OHM > 0 && u_set / LOAD_OHM > i_set) {
            // load wants more current than the limit
            hw.i_out = i_set;
            hw.u_out = i_set * LOAD_OHM;
            hw.cc = true;
        } else {
            hw.u_out = u_set;
            hw.i_out = LOAD_OHM > 0 ? u_set / LOAD_OHM : 0;
            hw.cv = true;
        }
    }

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
        start_us = now_us;
        module_context->rate_last_us = now_us;
        last_update_us = now_us;
        adc_start_us = now_us;
        mon_read_seq = 0;
        memset(&global_vars, 0, sizeof(global_vars));
        memset(&hw, 0, sizeof(hw));
        ch_init();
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

    // main loop of the firmware (dcp405_tick)
    update_model();
    ch_tick();
    dib_scpi_poll();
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
