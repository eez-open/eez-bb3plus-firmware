/*
DCP405+ firmware as a dynamic library for the BB3+ simulator.

The part of the STM32 firmware that doesn't depend on the STM32 HAL is reused
as is (Core/Src/dcp405: protocol.c - frames, channel.c - the power channel
core, cal.c - calibration, scpi.c and module_scpi.c - SCPI commands,
dac_output.c - FIXED/RAMP/WAVEFORM output execution, module_assets.c), while
the hardware (IOEXP, DAC, ADC, EEPROM, SPI, USB, ...) is replaced by this file: the
hw_... functions of channel.h with a simple model of the power stage
(resistive load), glued to the module library interface
(bb3-module.h).

Each transmit() is one SPI frame exchange. As on the real SPI link, the frame
sent to BB3+ was built before the frame from BB3+ was received (the response
to a frame is in the next exchange), BB3+ relies on it, e.g. it ignores the
response to the assets request frame.
*/

#include <ctype.h>
#include <math.h>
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
#include "../../Core/Src/dcp405/module_scpi.h"

// BB3+ has its own DCP405 module with type 405, so the simulated one gets a
// different type.
#define MODULE_TYPE 10405

// Resistive load connected to the output (SIMUlator:LOAD), 0 is a short
// circuit, INFINITY an open circuit.
#define LOAD_OHM_MIN 0.0f
#define LOAD_OHM_MAX 10000000.0f
#define LOAD_OHM_DEF 10.0f

// Raw ADC readings kept for the field sample streams above 1 kSPS, 1 s at
// 128 kSPS
#define RAW_RING_SIZE (1U << 17)

// DAC tick period, see DAC_TICK_PERIOD_SEC
#define DAC_TICK_PERIOD_US 200U

#define DAC_MAX 65535.0f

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
// Library name and test settings
//
// The library name is its file name without "module-" and the extension,
// "dcp405plus" for module-dcp405plus.dll. A copy of the library with
// another name (e.g. module-dcp405plus2.dll) is a second module, with its
// own EEPROM file. Environment variables with the upper case name as the
// prefix (e.g. DCP405PLUS2_ADC_PPM) set, for the tests:
//   <NAME>_ADC_PPM       ADC clock error in ppm (the clocks of two modules
//                        drift apart), default 0
//   <NAME>_TEST_SINE_HZ  U_mon measures 10 V + 5 V sine of this frequency,
//                        the same signal for all the modules (the phase is
//                        from the PC clock), default 0 - off
//   <NAME>_FRAME_LIMIT   at most this many bytes of each frame are used
//                        (a slower link than the real one), default 0 - all
//   <NAME>_RAW_KEPT      raw readings kept for the field sample streams, e.g.
//                        992 as on the module (1024 - 32 margin), default 0 -
//                        RAW_RING_SIZE

static char library_name[64] = "dcp405plus";
static double adc_ppm;
static double test_sine_hz;
static double frame_limit;
static uint32_t raw_kept = RAW_RING_SIZE;

static void init_library_name(void) {
#ifdef _WIN32
    HMODULE module = NULL;
    char path[MAX_PATH] = "";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&init_library_name, &module)) {
        GetModuleFileNameA(module, path, sizeof(path));
    }
    const char *base = strrchr(path, '\\');
    base = base ? base + 1 : path;
    if (strncmp(base, "module-", 7) == 0) {
        base += 7;
    }
    size_t n = strcspn(base, ".");
    if (n > 0 && n < sizeof(library_name)) {
        memcpy(library_name, base, n);
        library_name[n] = 0;
    }
#endif
}

static double get_env_number(const char *suffix) {
    char name[sizeof(library_name) + 32];
    size_t i;
    for (i = 0; library_name[i] && i < sizeof(library_name); i++) {
        name[i] = isalnum((unsigned char)library_name[i]) ? (char)toupper((unsigned char)library_name[i]) : '_';
    }
    snprintf(name + i, sizeof(name) - i, "%s", suffix);
    const char *value = getenv(name);
    return value ? atof(value) : 0;
}

////////////////////////////////////////////////////////////////////////////////
// Simulated hardware
//
// State is shared by all the module instances of the library, i.e. one
// simulated DCP405+ per library (see the library name above).

dcp405_global_vars_t global_vars;

static struct {
    bool output_enabled;
    uint8_t current_range;
    bool ovp_enabled;
    bool remote_sense;
    bool remote_programming;

    float load_ohm;

    // power stage output
    float u_out;
    float i_out;
    bool cc;
    bool cv;
} hw;

// time up to which the DAC ticks are done
static uint64_t last_update_us;

// ADC samples are "captured" at the ADC rate (with the clock error) since the
// start, the raw readings of the samples taken up to the last DAC tick are in
// raw_ring, raw_write_seq is the number of them. The rate is adc_nominal_rate
// since the sample rate_start_seq (at rate_start_us, see
// hw_mon_rate_switch_begin).
static uint32_t adc_nominal_rate;
static double adc_rate;
static uint64_t rate_start_us;
static uint32_t rate_start_seq;
static int32_t raw_ring[RAW_RING_SIZE][2];
static uint32_t raw_write_seq;
static uint32_t mon_read_seq;

// the ADS131A04 OSR values, CH_MON_F_MOD / OSR are the rates
static const uint16_t osr_values[] = { 4096, 2048, 1024, 800, 768, 512, 400, 384, 256, 200, 192, 128, 96, 64, 48, 32 };

// exact samples per second of the rate (CH_MON_F_MOD / OSR rounded down), 0
// if the ADC doesn't have it
static double get_exact_rate(uint32_t rate) {
    for (size_t i = 0; i < sizeof(osr_values) / sizeof(osr_values[0]); i++) {
        if (CH_MON_F_MOD / osr_values[i] == rate) {
            return (double)CH_MON_F_MOD / osr_values[i];
        }
    }
    return 0;
}

static void set_adc_rate(uint32_t rate, uint64_t time_us, uint32_t seq) {
    adc_nominal_rate = rate;
    adc_rate = get_exact_rate(rate) * (1.0 + adc_ppm * 1e-6);
    rate_start_us = time_us;
    rate_start_seq = seq;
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

static float range_dac_full_scale(uint8_t range) {
    return range == CH_CURRENT_RANGE_LOW ? CH_I_DAC_FULL_SCALE / 100.0f : CH_I_DAC_FULL_SCALE;
}

static float range_mon_full_scale(uint8_t range) {
    return range == CH_CURRENT_RANGE_LOW ? CH_I_MON_FULL_SCALE / 100.0f : CH_I_MON_FULL_SCALE;
}

// position of the time in the ADC samples, the integer part is the number of
// the samples taken by then
static double adc_position_at(uint64_t time_us) {
    return rate_start_seq + (double)(time_us - rate_start_us) * adc_rate / 1e6;
}

static uint32_t adc_seq_at(uint64_t time_us) {
    return rate_start_seq + (uint32_t)((double)(time_us - rate_start_us) * adc_rate / 1e6);
}

// Takes the ADC samples up to the time with the current output values.
static void take_adc_samples(uint64_t time_us) {
    uint32_t seq = adc_seq_at(time_us);
    if (seq - raw_write_seq > RAW_RING_SIZE) {
        // only the newest are kept anyway
        raw_write_seq = seq - RAW_RING_SIZE;
    }

    int32_t i_raw = (int32_t)(hw.i_out / range_mon_full_scale(hw.current_range) * CH_MON_RAW_MAX);
    int32_t u_raw = (int32_t)(hw.u_out / CH_U_MON_FULL_SCALE * CH_MON_RAW_MAX);
    for (; raw_write_seq != seq; raw_write_seq++) {
        if (test_sine_hz > 0) {
            double t = ((double)rate_start_us + (double)(int32_t)(raw_write_seq - rate_start_seq) * 1e6 / adc_rate) / 1e6;
            double u = 10.0 + 5.0 * sin(2 * 3.141592653589793 * test_sine_hz * fmod(t, 1000.0 / test_sine_hz));
            u_raw = (int32_t)(u / CH_U_MON_FULL_SCALE * CH_MON_RAW_MAX);
        }
        raw_ring[raw_write_seq % RAW_RING_SIZE][0] = u_raw;
        raw_ring[raw_write_seq % RAW_RING_SIZE][1] = i_raw;
    }
}

// Average of the raw readings taken since the last call.
bool hw_read_mon(float *u_mon, float *i_mon, uint32_t *num_samples, uint32_t *end_seq) {
    uint32_t seq = raw_write_seq;
    if (seq == mon_read_seq) {
        return false;
    }
    if (seq - mon_read_seq > RAW_RING_SIZE) {
        mon_read_seq = seq - RAW_RING_SIZE;
    }

    double u_sum = 0;
    double i_sum = 0;
    uint32_t n = seq - mon_read_seq;
    for (uint32_t i = 0; i < n; i++) {
        u_sum += raw_ring[(mon_read_seq + i) % RAW_RING_SIZE][0];
        i_sum += raw_ring[(mon_read_seq + i) % RAW_RING_SIZE][1];
    }
    mon_read_seq = seq;

    *u_mon = (float)(u_sum / n / CH_MON_RAW_MAX);
    *i_mon = (float)(i_sum / n / CH_MON_RAW_MAX);
    *num_samples = n;
    *end_seq = seq;
    return true;
}

uint32_t hw_mon_sample_rate(void) {
    return adc_nominal_rate;
}

static void update_model(void);

bool hw_mon_rate_switch_begin(uint32_t rate, uint32_t *seq) {
    if (!(get_exact_rate(rate) > 0)) {
        return false;
    }
    // the samples so far at the old rate, from the last DAC tick on at the
    // new one
    update_model();
    set_adc_rate(rate, last_update_us, raw_write_seq);
    *seq = raw_write_seq;
    return true;
}

void hw_mon_rate_switch_end(void) {
}

uint32_t hw_mon_write_seq(void) {
    return raw_write_seq;
}

uint32_t hw_mon_oldest_seq(void) {
    return raw_write_seq - raw_kept;
}

bool hw_get_mon_reading(uint32_t seq, int32_t *u_raw, int32_t *i_raw) {
    if (raw_write_seq - seq - 1 >= raw_kept) {
        return false;
    }
    *u_raw = raw_ring[seq % RAW_RING_SIZE][0];
    *i_raw = raw_ring[seq % RAW_RING_SIZE][1];
    return true;
}

bool hw_read_temperature(float *temperature) {
    *temperature = 25.0f;
    return true;
}

// the CPU load is not measured in the simulator
void hw_diag_lines(cal_line_t line, void *ctx) {
    char buffer[48];
    snprintf(buffer, sizeof(buffer), "ADC_RATE=%lu SPS", (unsigned long)global_vars.adc_sps_rate);
    line(ctx, buffer);
}

////////////////////////////////////////////////////////////////////////////////
// EEPROM: kept in the file <library name>-eeprom.bin (dcp405plus-eeprom.bin)
// in the current directory (the BB3+ simulator directory)

static uint8_t eeprom_data[HW_EEPROM_SIZE];
static bool eeprom_loaded;
static char eeprom_file_name[sizeof(library_name) + 16];

static void eeprom_load(void) {
    if (eeprom_loaded) {
        return;
    }
    eeprom_loaded = true;
    snprintf(eeprom_file_name, sizeof(eeprom_file_name), "%s-eeprom.bin", library_name);
    // erased EEPROM is all ones
    memset(eeprom_data, 0xFF, sizeof(eeprom_data));
    FILE *fp = fopen(eeprom_file_name, "rb");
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
    FILE *fp = fopen(eeprom_file_name, "wb");
    if (!fp) {
        return false;
    }
    size_t n = fwrite(eeprom_data, 1, sizeof(eeprom_data), fp);
    fclose(fp);
    return n == sizeof(eeprom_data);
}

////////////////////////////////////////////////////////////////////////////////
// Power stage model

// Output of the power stage for the DAC values.
static void update_output(void) {
    float u_set = global_vars.u_dac * CH_U_DAC_FULL_SCALE / DAC_MAX;
    float i_set = global_vars.i_dac * range_dac_full_scale(hw.current_range) / DAC_MAX;

    hw.u_out = 0;
    hw.i_out = 0;
    hw.cc = false;
    hw.cv = false;

    if (hw.output_enabled) {
        // i_set * INFINITY is INFINITY (NAN if i_set is 0), so an open circuit
        // is always CV
        if (u_set > i_set * hw.load_ohm) {
            // load wants more current than the limit
            hw.i_out = i_set;
            hw.u_out = i_set * hw.load_ohm;
            hw.cc = true;
        } else {
            hw.u_out = u_set;
            hw.i_out = hw.load_ohm > 0 ? u_set / hw.load_ohm : 0;
            hw.cv = true;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// SIMUlator commands, on the module they are an undefined header (scpi.c)

int scpi_cmd_simulatorLoad(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t resistance) {
    (void)channel;
    switch (resistance.special) {
    case BB3_SCPI_NUMBER_VALUE:
        if (resistance.value < LOAD_OHM_MIN || resistance.value > LOAD_OHM_MAX) {
            bb3_scpi_error_push(req, BB3_SCPI_ERROR_DATA_OUT_OF_RANGE);
            return BB3_SCPI_ERR;
        }
        hw.load_ohm = (float)resistance.value;
        break;
    case BB3_SCPI_NUMBER_MIN:
        hw.load_ohm = LOAD_OHM_MIN;
        break;
    case BB3_SCPI_NUMBER_MAX:
        hw.load_ohm = LOAD_OHM_MAX;
        break;
    case BB3_SCPI_NUMBER_DEF:
        hw.load_ohm = LOAD_OHM_DEF;
        break;
    case BB3_SCPI_NUMBER_INF:
        hw.load_ohm = INFINITY;
        break;
    default:
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return BB3_SCPI_ERR;
    }
    return BB3_SCPI_OK;
}

int scpi_cmd_simulatorLoadQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    (void)channel;
    float load = hw.load_ohm;
    if (value) {
        if (value->special == BB3_SCPI_NUMBER_MIN) {
            load = LOAD_OHM_MIN;
        } else if (value->special == BB3_SCPI_NUMBER_MAX) {
            load = LOAD_OHM_MAX;
        } else if (value->special == BB3_SCPI_NUMBER_DEF) {
            load = LOAD_OHM_DEF;
        } else {
            bb3_scpi_error_push(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return BB3_SCPI_ERR;
        }
    }
    bb3_scpi_result_number(req, load);
    return BB3_SCPI_OK;
}

// Advances the DAC output (ramps, waveforms) by the DAC ticks that should have
// happened since the last update, the output of the power stage follows each
// tick and the ADC samples are taken with it.
static void update_model(void) {
    uint64_t now_us = get_tick_us();

    uint64_t elapsed_us = now_us - last_update_us;
    // don't spin for too long if BB3+ didn't talk to us for a while
    if (elapsed_us > 10000000U) {
        last_update_us = now_us - 10000000U;
        elapsed_us = 10000000U;
    }
    uint32_t ticks = (uint32_t)(elapsed_us / DAC_TICK_PERIOD_US);

    for (uint32_t i = 0; i < ticks; i++) {
        dac_compute_values(&global_vars.u_dac, &global_vars.i_dac);
        update_output();
        last_update_us += DAC_TICK_PERIOD_US;
        take_adc_samples(last_update_us);
    }

    // the output enable, current range, ... change between the ticks
    update_output();

    global_vars.adc_sps_rate = adc_nominal_rate;
    bb3_set_adc_sps_rate(global_vars.adc_sps_rate);
}

////////////////////////////////////////////////////////////////////////////////
// Module library

// largest frame supported
#define MAX_FRAME_SIZE 4096

typedef struct {
    // frame to be sent in the next exchange, built in the previous one
    uint8_t tx_frame[MAX_FRAME_SIZE];

    // state of the link with the master (protocol.c, bb3-module.h)
    bb3_link_t link;

    // transfer rate measurement
    uint64_t rate_last_us;
    uint32_t rate_count;
} module_context_t;

static void *create_module_context(void) {
    module_context_t *module_context = (module_context_t *)calloc(1, sizeof(module_context_t));
    if (module_context) {
        init_library_name();
        adc_ppm = get_env_number("_ADC_PPM");
        test_sine_hz = get_env_number("_TEST_SINE_HZ");
        frame_limit = get_env_number("_FRAME_LIMIT");
        double kept = get_env_number("_RAW_KEPT");
        raw_kept = kept >= 64 && kept < RAW_RING_SIZE ? (uint32_t)kept : RAW_RING_SIZE;
        if (adc_ppm != 0 || test_sine_hz != 0 || frame_limit != 0) {
            printf("%s: ADC clock error %g ppm, test sine %g Hz, frame limit %g\n", library_name, adc_ppm, test_sine_hz, frame_limit);
        }

        uint64_t now_us = get_tick_us();
        start_us = now_us;
        module_context->rate_last_us = now_us;
        last_update_us = now_us;
        set_adc_rate(CH_MON_SAMPLE_RATE_DEFAULT, now_us, 0);
        raw_write_seq = 0;
        mon_read_seq = 0;
        memset(&global_vars, 0, sizeof(global_vars));
        memset(&hw, 0, sizeof(hw));
        hw.load_ohm = LOAD_OHM_DEF;
        protocol_init();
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

    bb3_on_frame_received(&module_context->link, in_data, (uint32_t)data_length);

    // main loop of the firmware (dcp405_tick)
    update_model();
    ch_tick();
    bb3_scpi_poll();
    update_model();

    // build the frame for the next exchange, the rest of the frame after the
    // fields is zero filled (BB3_FIELD_TAG_NONE), same as in spi.c
    memset(module_context->tx_frame, 0, (size_t)data_length);
    // not the assets, they continue from the start of each frame up to its
    // end
    uint32_t frame_size = (uint32_t)data_length;
    if (frame_limit >= 64 && frame_limit < frame_size && !module_context->link.assets_sending) {
        frame_size = (uint32_t)frame_limit;
    }
    bb3_build_frame(&module_context->link, module_context->tx_frame, frame_size);

    return 0;
}

// Sync pulse: the ADC samples taken by now are before it.
static void sync_pulse(void *module_context) {
    (void)module_context;
    update_model();
    uint64_t now_us = get_tick_us();
    double position = adc_position_at(now_us);
    bb3_streams_on_sync_pulse(adc_seq_at(now_us), (float)(position - floor(position)));
    // *TRG starts the execution at the pulse
    tr_on_sync_pulse();
}

static BB3_ModuleLibrary module_library = {
    MODULE_TYPE,
    "DCP405+ Sim",
    create_module_context,
    destroy_module_context,
    transmit,
    sync_pulse
};

BB3_DLLEXPORT BB3_ModuleLibrary *BB3_get_module_library() {
    return &module_library;
}
