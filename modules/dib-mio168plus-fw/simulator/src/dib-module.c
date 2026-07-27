/*
MIO168+ firmware as a dynamic library for the BB3+ simulator.

The scope is to test and debug the comm protocol and the SCPI commands between
BB3+ and MIO168+, so the protocol and the logic part of the STM32 firmware are
reused as is (protocol.c, assets.c, scpi.c, dib_scpi.c, aout.c, pwm.c,
afe3/ain.c from Core/Src/mio168), while the hardware (ADC, DIN, SPI, USB, ...)
is not emulated: this file only provides the hardware driver functions, with
made up values, and glues protocol.c to the DIB module library interface
(bb3p-dib-module.h).

Each transmit() is one SPI frame exchange. As on the real SPI link, the frame
sent to BB3+ was built before the frame from BB3+ was received (the response
to a frame is in the next exchange), BB3+ relies on it, e.g. it ignores the
response to the assets request frame.
*/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#include "../../Core/Src/mio168/afe3/afe3.h"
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
// Simulated hardware: replaces the STM32 drivers (afe3/adc.c, afe3/ioexp.c,
// afe3/relay.c, din.c, dout.c, dac.c, pwm_tim4.c, funcgen_tim7.c, the IO
// lock in cs.c), the logic (afe3/ain.c, aout.c, pwm.c, funcgen.c, scpi.c) is
// the same as in the firmware.
//
// State is shared by all the module instances, i.e. only one simulated MIO168+
// is supported.

uint32_t HAL_GetTick(void) {
    return get_tick_ms();
}

void HAL_Delay(uint32_t ms) {
#ifdef _WIN32
    Sleep(ms);
#else
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
#endif
}

// ADC PGA gains
static uint8_t adc_gain[AIN_NUM_CHANNELS] = { 1, 1, 1, 1 };

bool adc_set_gain(uint8_t channel, uint8_t gain) {
    if (channel >= AIN_NUM_CHANNELS || !(gain == 1 || gain == 2 || gain == 4 || gain == 8 || gain == 12)) {
        return false;
    }
    adc_gain[channel] = gain;
    return true;
}

// IOEXP1: DIN, port 1 outputs; AFE3+ is detected (AFE_ID0 = 1, AFE_ID1 = 0),
// DAC alarm is not active (high)
static uint8_t din_state;
static uint8_t ioexp1_outputs;

bool read_din(uint8_t *state) {
    *state = din_state;
    return true;
}

bool ioexp1_set_outputs(uint8_t outputs) {
    ioexp1_outputs = outputs & IOEXP1_OUTPUTS_MASK;
    return true;
}

uint8_t ioexp1_get_outputs(void) {
    return ioexp1_outputs;
}

bool ioexp1_read_inputs(uint8_t *inputs) {
    *inputs = ioexp1_outputs | IOEXP1_AFE_ID0 | IOEXP1_DAC_ALARM;
    return true;
}

// DOUT
static uint8_t dout_state;

bool write_dout(uint8_t state) {
    dout_state = state;
    return true;
}

uint8_t get_dout(void) {
    return dout_state;
}

// AFE3 IOEXP and relay driver, DIAG inputs high (no fault)
static uint8_t afe3_ioexp_outputs;
static uint8_t afe3_relay_outputs;

bool afe3_ioexp_init(void) {
    afe3_ioexp_outputs = 0;
    return true;
}

bool afe3_ioexp_set_outputs(uint8_t outputs) {
    afe3_ioexp_outputs = outputs;
    return true;
}

uint8_t afe3_ioexp_get_outputs(void) {
    return afe3_ioexp_outputs;
}

bool afe3_ioexp_read_diag(uint8_t *diag) {
    *diag = AFE3_IOEXP_DIAG_1 | AFE3_IOEXP_DIAG_2;
    return true;
}

bool afe3_relay_init(void) {
    afe3_relay_outputs = 0;
    return true;
}

bool afe3_relay_set_outputs(uint8_t outputs) {
    afe3_relay_outputs = outputs;
    return true;
}

uint8_t afe3_relay_get_outputs(void) {
    return afe3_relay_outputs;
}

// EEPROM: kept in the file mio168plus-eeprom.bin in the current directory
// (the simulator directory), so the calibration survives restarts
#define EEPROM_FILE_NAME "mio168plus-eeprom.bin"

static uint8_t eeprom_data[EEPROM_SIZE];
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

bool eeprom_read(uint16_t address, void *data, uint16_t size) {
    if ((uint32_t)address + size > EEPROM_SIZE) {
        return false;
    }
    eeprom_load();
    memcpy(data, eeprom_data + address, size);
    return true;
}

bool eeprom_write(uint16_t address, const void *data, uint16_t size) {
    if ((uint32_t)address + size > EEPROM_SIZE) {
        return false;
    }
    eeprom_load();
    memcpy(eeprom_data + address, data, size);
    FILE *fp = fopen(EEPROM_FILE_NAME, "wb");
    if (!fp) {
        return false;
    }
    bool ok = fwrite(eeprom_data, 1, sizeof(eeprom_data), fp) == sizeof(eeprom_data);
    fclose(fp);
    return ok;
}

// DACs: the written registers are kept, the output values are looped back to
// the analog inputs (see update_inputs)
static uint16_t dac7760_regs_control[2];
static uint16_t dac7760_regs_data[2];
static uint16_t dac7563_codes[2];

bool dac7760_write(uint8_t dac, uint8_t reg, uint16_t value) {
    if (dac >= 2) {
        return false;
    }
    if (reg == DAC7760_REG_CONTROL) {
        dac7760_regs_control[dac] = value;
    } else if (reg == DAC7760_REG_DATA) {
        dac7760_regs_data[dac] = value;
    } else if (reg == DAC7760_REG_RESET) {
        dac7760_regs_control[dac] = 0;
        dac7760_regs_data[dac] = 0;
    }
    return true;
}

bool dac7563_init(void) {
    return true;
}

bool dac7563_write(uint8_t channel, uint16_t code) {
    if (channel >= 2) {
        return false;
    }
    dac7563_codes[channel] = code;
    return true;
}

// output of the DAC7760, V or A (0 if the output is off)
static double get_dac7760_output(uint8_t dac, bool *is_current) {
    static const double limits[8][2] = {
        { 0, 5.0 }, { 0, 10.0 }, { -5.0, 5.0 }, { -10.0, 10.0 },
        { 0, 0 }, { 0.004, 0.020 }, { 0, 0.020 }, { 0, 0.024 },
    };
    uint16_t control = dac7760_regs_control[dac];
    uint8_t range = control & 0x07;
    *is_current = range >= DAC7760_RANGE_4_20MA;
    if (!(control & DAC7760_CONTROL_OUTEN)) {
        return 0;
    }
    double code = (dac7760_regs_data[dac] >> 4) / 4095.0;
    return limits[range][0] + code * (limits[range][1] - limits[range][0]);
}

// output of the DAC7563 channel, V: 8.25 * (Vdac - 1.25)
static double get_dac7563_output(uint8_t channel) {
    return 8.25 * (dac7563_codes[channel] * 2.5 / 4096.0 - 1.25);
}

void pwm_tim4_write(uint16_t prescaler, uint16_t period, uint32_t pulse1, uint32_t pulse2) {
    (void)prescaler;
    (void)period;
    (void)pulse1;
    (void)pulse2;
}

// IO lock: there is no sample interrupt, funcgen_on_sample is called from
// update_inputs
void io_lock(void) {
}

void io_unlock(void) {
}

static bool funcgen_timer_enabled;

void funcgen_tim7_init(void) {
}

void funcgen_tim7_enable(bool enable) {
    funcgen_timer_enabled = enable;
}

// Inputs:
//   AIN1, AIN2: made up mains, 230 V RMS (325 V peak) and 2 A peak, 50 Hz,
//               the current lags by 30 degrees (AC analysis: P = 281.5 W,
//               Q = 162.5 var, S = 325 VA, PF = 0.866), plus a bit of noise
//   AIN3: AOUT3 output voltage (loopback)
//   AIN4: AOUT1 output current, 0 if AOUT1 is not in current mode or is off
//         (loopback)
//   DIN: DOUT (loopback)
#define MAINS_FREQUENCY 50.0
#define MAINS_VOLTAGE_PEAK 325.0
#define MAINS_CURRENT_PEAK 2.0
#define MAINS_CURRENT_LAG (30.0 * 3.14159265358979323846 / 180.0)

#define ADC_FULL_SCALE (1 << 23)

static double get_input(uint8_t channel, double t) {
    double w = 2.0 * 3.14159265358979323846 * MAINS_FREQUENCY;
    if (channel == 0) {
        return MAINS_VOLTAGE_PEAK * sin(w * t) + 0.01 * ((double)rand() / RAND_MAX - 0.5);
    }
    if (channel == 1) {
        return MAINS_CURRENT_PEAK * sin(w * t - MAINS_CURRENT_LAG) + 1E-4 * ((double)rand() / RAND_MAX - 0.5);
    }
    if (channel == 2) {
        return get_dac7563_output(0);
    }
    bool is_current;
    double value = get_dac7760_output(0, &is_current);
    return is_current ? value : 0;
}

static int32_t get_raw_sample(uint8_t channel, double t) {
    uint8_t range = ain_get_range(channel);
    if (range == AIN_RANGE_NOT_SET) {
        return 0;
    }

    double raw = get_input(channel, t) / ain_get_full_scale(channel, range) * ADC_FULL_SCALE;
    // ADC saturates
    if (raw > ADC_FULL_SCALE - 1) {
        raw = ADC_FULL_SCALE - 1;
    } else if (raw < -ADC_FULL_SCALE) {
        raw = -ADC_FULL_SCALE;
    }
    return (int32_t)raw;
}

// Time since the last call is simulated in 1 ms steps: function generator
// samples (FUNCGEN_SAMPLE_RATE, if running), then the ADC sample
// (AIN_SAMPLE_RATE is 1000).
static uint32_t last_sample_tick;

static void update_inputs(uint32_t now) {
    uint32_t num_ms = now - last_sample_tick;
    // at most 1 s, e.g. after the simulator was paused
    if (num_ms > 1000) {
        num_ms = 1000;
    }
    for (uint32_t i = num_ms; i > 0; i--) {
        if (funcgen_timer_enabled) {
            for (uint32_t j = 0; j < FUNCGEN_SAMPLE_RATE / 1000; j++) {
                funcgen_on_sample();
            }
        }

        double t = ((now - (i - 1)) % 1000000U) / 1000.0;
        int32_t raw[AIN_NUM_CHANNELS];
        for (uint8_t channel = 0; channel < AIN_NUM_CHANNELS; channel++) {
            raw[channel] = get_raw_sample(channel, t);
        }
        ain_on_samples(raw);
    }
    last_sample_tick = now;

    din_state = dout_state;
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
    cal_init();
    pwm_init();
    aout_init();
    ain_init();
    funcgen_init();
    last_sample_tick = get_tick_ms();
    dib_scpi_init();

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
