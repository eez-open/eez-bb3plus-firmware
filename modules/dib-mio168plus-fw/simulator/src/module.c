/*
MIO168+ firmware as a dynamic library for the BB3+ simulator.

The scope is to test and debug the comm protocol and the SCPI commands between
BB3+ and MIO168+, so the protocol and the logic part of the STM32 firmware are
reused as is (the files CMakeLists.txt lists), while the hardware (ADC, DIN,
SPI, USB, ...) is not emulated: this file only provides the hardware driver
functions, with made up values, and glues protocol.c to the module library
interface (bb3-module-library.h).

Each transmit() is one SPI frame exchange. As on the real SPI link, the frame
sent to BB3+ was built before the frame from BB3+ was received (the response
to a frame is in the next exchange), BB3+ relies on it, e.g. it ignores the
response to the assets request frame.
*/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#include "../../Core/Src/mio168/afe3/afe3.h"

// the helpers for the simulator libraries: the time, the library name, the
// frame exchange, the EEPROM file
#include <bb3-module-sim.h>

// The type the BB3+ simulator stores for the slot, a type of its own in the
// simulator (BB3+ has no built-in module types), see "Running in the
// simulator" in docs/module_firmware.md.
#define MODULE_TYPE 10168

////////////////////////////////////////////////////////////////////////////////
// Library name and test settings
//
// The library name is its file name without "module-" and the extension,
// "mio168plus" for module-mio168plus.dll (bb3_sim_get_library_name).
// Environment variables with the upper case name as the prefix (e.g.
// MIO168PLUS_ADC_PPM, bb3_sim_get_env_number) set, for the tests:
//   <NAME>_ADC_PPM       ADC clock error in ppm (the clocks of two modules
//                        drift apart), default 0
//   <NAME>_TEST_SINE_HZ  AIN1 measures 10 V + 5 V sine of this frequency
//                        instead of the mains voltage, the same signal as the
//                        DCP405+ simulator test sine (the phase is from the PC
//                        clock), default 0 - off
//   <NAME>_TEST_DIN_HZ   DIN is a binary counter incremented at this
//                        frequency instead of the DOUT loopback (DIN1 toggles
//                        at the half of it), default 0 - off
//   <NAME>_FRAME_LIMIT   at most this many bytes of each frame are used
//                        (a slower link than the real one), default 0 - all

static char library_name[64] = "mio168plus";
static double adc_ppm;
static double test_sine_hz;
static double test_din_hz;

////////////////////////////////////////////////////////////////////////////////
// Simulated hardware: replaces the STM32 drivers (the files CMakeLists.txt
// doesn't list: afe3/adc.c, the AFE3 IOEXP and relay driver, DIN, DOUT, the
// DACs, the PWM and function generator timers, the IO lock, the EEPROM), the
// logic is the same as in the firmware.
//
// The state is in global variables, so one library is one MIO168+. For a
// second MIO168+ the simulator loads a copy of the library, with another
// library name and so its own EEPROM file.

uint32_t HAL_GetTick(void) {
    return (uint32_t)(bb3_sim_time_us() / 1000U);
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

bool din_read(uint8_t *state) {
    *state = din_state;
    return true;
}

bool ioexp1_set_outputs(uint8_t outputs) {
    ioexp1_outputs = outputs & IOEXP1_OUTPUTS_MASK;
    return true;
}

bool ioexp1_set_output(uint8_t output, bool on) {
    uint8_t outputs = ioexp1_get_outputs();
    uint8_t new_outputs = on ? (uint8_t)(outputs | output) : (uint8_t)(outputs & ~output);
    return new_outputs == outputs || ioexp1_set_outputs(new_outputs);
}

bool ioexp1_get_output(uint8_t output) {
    return (ioexp1_get_outputs() & output) != 0;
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

bool dout_hw_write(uint8_t state) {
    dout_state = state;
    return true;
}

uint8_t dout_hw_get(void) {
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

// EEPROM: kept in the file <library name>-eeprom.bin in the current directory
// (the simulator directory), so the calibration survives restarts, e.g.
// mio168plus-eeprom.bin. Loaded in create_module_context, before cal_init.
static uint8_t eeprom_data[EEPROM_SIZE];
static bb3_sim_eeprom_t eeprom;

bool eeprom_read(uint16_t address, void *data, uint16_t size) {
    return bb3_sim_eeprom_read(&eeprom, address, data, size);
}

bool eeprom_write(uint16_t address, const void *data, uint16_t size) {
    return bb3_sim_eeprom_write(&eeprom, address, data, size);
}

// The unique device ID, from the library name, so each copy of the library
// has its own
static uint32_t get_unique_id_word(int index) {
    uint32_t id[3];
    bb3_sim_get_unique_id(library_name, id);
    return id[index];
}

uint32_t HAL_GetUIDw0(void) {
    return get_unique_id_word(0);
}

uint32_t HAL_GetUIDw1(void) {
    return get_unique_id_word(1);
}

uint32_t HAL_GetUIDw2(void) {
    return get_unique_id_word(2);
}

// DACs: the written registers are kept, the output values are looped back to
// the analog inputs (see get_input)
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
    uint8_t range = control & DAC7760_CONTROL_RANGE_MASK;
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
// take_readings
void io_lock(void) {
}

void io_unlock(void) {
}

static bool funcgen_timer_enabled;

void funcgen_tim7_enable(bool enable) {
    funcgen_timer_enabled = enable;
}

// Inputs:
//   AIN1, AIN2: made up mains, 230 V RMS (325 V peak) and 2 A peak, 50 Hz,
//               the current lags by 30 degrees (AC analysis: P = 281.5 W,
//               Q = 162.5 var, S = 325 VA, PF = 0.866), plus a bit of noise.
//               AIN1 is the test sine instead, if set (<NAME>_TEST_SINE_HZ).
//   AIN3: AOUT3 output voltage (loopback)
//   AIN4: AOUT1 output current, 0 if AOUT1 is not in current mode or is off
//         (loopback)
//   DIN: DOUT (loopback) or the test counter (<NAME>_TEST_DIN_HZ)
#define MAINS_FREQUENCY 50.0
#define MAINS_VOLTAGE_PEAK 325.0
#define MAINS_CURRENT_PEAK 2.0
#define MAINS_CURRENT_LAG (30.0 * 3.14159265358979323846 / 180.0)

#define PI 3.14159265358979323846

// t: PC clock time in seconds
static double get_input(uint8_t channel, double t) {
    if (channel == 0) {
        if (test_sine_hz > 0) {
            return 10.0 + 5.0 * sin(2 * PI * test_sine_hz * fmod(t, 1000.0 / test_sine_hz));
        }
        return MAINS_VOLTAGE_PEAK * sin(2 * PI * MAINS_FREQUENCY * fmod(t, 1.0)) + 0.01 * ((double)rand() / RAND_MAX - 0.5);
    }
    if (channel == 1) {
        return MAINS_CURRENT_PEAK * sin(2 * PI * MAINS_FREQUENCY * fmod(t, 1.0) - MAINS_CURRENT_LAG) + 1E-4 * ((double)rand() / RAND_MAX - 0.5);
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

// The ADC readings are "taken" at the ADC rate (with the clock error) since
// adc_start_us, reading_seq of them so far, the function generator samples
// (FUNCGEN_SAMPLE_RATE, the MCU clock) before each one. The rate is
// adc_nominal_rate since the reading rate_start_seq (at rate_start_us, see
// adc_rate_switch_begin), the readings have the bits of
// adc_get_raw_format.
static uint64_t adc_start_us;
static uint32_t adc_nominal_rate = AIN_READINGS_PER_SECOND;
static double adc_rate;
static uint64_t rate_start_us;
static uint32_t rate_start_seq;
static uint32_t reading_seq;
static float sync_pulse_fraction;
static uint64_t funcgen_samples;

// get_sync_position (streams.c): the readings taken, and the part of the
// reading in progress at the sync pulse (sync_pulse)
uint32_t adc_get_conversion_count(void) {
    return reading_seq;
}

float adc_get_conversion_fraction(void) {
    return sync_pulse_fraction;
}

// number of the ADC readings taken by the time
static uint32_t adc_seq_at(uint64_t time_us) {
    return rate_start_seq + (uint32_t)((double)(time_us - rate_start_us) * adc_rate / 1e6);
}

// the time of the reading (seconds since adc_start_us)
static double reading_time(uint32_t seq) {
    return (double)(rate_start_us - adc_start_us) / 1e6 + (double)(int32_t)(seq - rate_start_seq) / adc_rate;
}

static void take_readings(uint64_t time_us);

bool adc_rate_switch_begin(uint32_t rate, uint32_t *reading) {
    if (rate != AIN_READINGS_PER_SECOND && rate != AIN_MID_READINGS_PER_SECOND && rate != AIN_MAX_READINGS_PER_SECOND) {
        return false;
    }
    // the readings so far at the old rate
    uint64_t now_us = bb3_sim_time_us();
    take_readings(now_us);
    rate_start_us = now_us;
    rate_start_seq = reading_seq;
    adc_nominal_rate = rate;
    adc_rate = rate * (1.0 + adc_ppm * 1e-6);
    *reading = reading_seq;
    return true;
}

void adc_rate_switch_end(void) {
}

bool adc_is_din_paused(void) {
    return adc_nominal_rate >= AIN_MAX_READINGS_PER_SECOND;
}

// as the ADS131E04: 24 bits at AIN_READINGS_PER_SECOND, 16 bits faster
bb3_sample_format_t adc_get_raw_format(uint32_t rate) {
    return rate > AIN_READINGS_PER_SECOND ? BB3_SAMPLE_FORMAT_INT16 : BB3_SAMPLE_FORMAT_INT24;
}

// Takes the ADC readings (and the DIN state at the end of each window) up to
// the time, as the ADC interrupt (afe3/adc.c).
static void take_readings(uint64_t time_us) {
    uint32_t seq_end = adc_seq_at(time_us);

    if (seq_end - reading_seq > READINGS_RING_SIZE) {
        // e.g. the simulator was paused, only the newest are kept anyway (the
        // readings meanwhile are lost)
        reading_seq = seq_end - READINGS_RING_SIZE;
        funcgen_samples = (uint64_t)(reading_time(reading_seq) * FUNCGEN_SAMPLE_RATE);
    }

    for (; reading_seq != seq_end; reading_seq++) {
        double seconds = reading_time(reading_seq);

        uint64_t funcgen_end = (uint64_t)(seconds * FUNCGEN_SAMPLE_RATE);
        if (funcgen_timer_enabled) {
            for (; funcgen_samples < funcgen_end; funcgen_samples++) {
                funcgen_on_sample();
            }
        } else {
            funcgen_samples = funcgen_end;
        }

        double t = adc_start_us / 1e6 + seconds;
        int32_t raw[AIN_NUM_CHANNELS];
        for (uint8_t channel = 0; channel < AIN_NUM_CHANNELS; channel++) {
            raw[channel] = get_raw_sample(channel, t);
            if (adc_get_raw_format(adc_nominal_rate) == BB3_SAMPLE_FORMAT_INT16) {
                // the top 16 bits
                raw[channel] = (raw[channel] >> 8) * 256;
            }
        }
        readings_set(reading_seq, raw, true);

        // DIN is not read at 64 kSPS (afe3/adc.c)
        if (readings_is_window_end(reading_seq) && !adc_is_din_paused()) {
            din_state = test_din_hz > 0 ? (uint8_t)(uint64_t)(t * test_din_hz) : dout_state;
            readings_set_din(readings_get_window(reading_seq), din_state);
        }
    }

    readings_publish(reading_seq);
}

// Main loop of the firmware (mio168_tick): the readings so far to the AIN
// samples and the field sample streams.
static void update_inputs(void) {
    take_readings(bb3_sim_time_us());
    readings_tick();
}

////////////////////////////////////////////////////////////////////////////////
// Module library

typedef struct {
    // the frame to be sent in the next exchange, built in the previous one,
    // and the frame limit (<NAME>_FRAME_LIMIT)
    bb3_sim_exchange_t exchange;

    // state of the link with BB3+ (protocol.c, bb3-module.h)
    bb3_link_t link;
    uint8_t field_versions[MODULE_NUM_FIELDS];
    bb3_stream_link_state_t stream_states[MIO168_NUM_STREAMS];
} module_context_t;

static void *create_module_context(void) {
    module_context_t *module_context = (module_context_t *)calloc(1, sizeof(module_context_t));
    if (module_context) {
        bb3_link_init(&module_context->link, module_context->field_versions, MODULE_NUM_FIELDS, module_context->stream_states, MIO168_NUM_STREAMS);
    }

    bb3_sim_get_library_name(library_name, sizeof(library_name));
    adc_ppm = bb3_sim_get_env_number(library_name, "_ADC_PPM");
    test_sine_hz = bb3_sim_get_env_number(library_name, "_TEST_SINE_HZ");
    test_din_hz = bb3_sim_get_env_number(library_name, "_TEST_DIN_HZ");
    double frame_limit = bb3_sim_get_env_number(library_name, "_FRAME_LIMIT");
    if (module_context && frame_limit > 0) {
        module_context->exchange.frame_limit = (uint32_t)frame_limit;
    }
    if (adc_ppm != 0 || test_sine_hz != 0 || test_din_hz != 0 || frame_limit != 0) {
        printf("%s: ADC clock error %g ppm, test sine %g Hz, test DIN %g Hz, frame limit %g\n", library_name, adc_ppm, test_sine_hz, test_din_hz, frame_limit);
    }

    // the EEPROM file of this library, before cal_init reads it
    bb3_sim_eeprom_init(&eeprom, eeprom_data, sizeof(eeprom_data), library_name);

    adc_start_us = bb3_sim_time_us();
    adc_nominal_rate = AIN_READINGS_PER_SECOND;
    adc_rate = AIN_READINGS_PER_SECOND * (1.0 + adc_ppm * 1e-6);
    rate_start_us = adc_start_us;
    rate_start_seq = 0;
    reading_seq = 0;
    funcgen_samples = 0;

    // same as in mio168_init()
    readings_init();
    cal_init();
    pwm_init();
    aout_init();
    ain_init();
    funcgen_init();
    protocol_init();

    return module_context;
}

static void destroy_module_context(void *module_context) {
    free(module_context);
}

static int transmit(void *module_context_, uint8_t *in_data, uint8_t *out_data, int data_length) {
    module_context_t *module_context = (module_context_t *)module_context_;

    update_inputs();

    // out_data gets the frame built in the previous exchange, the runtime the
    // received frame
    if (!bb3_sim_receive(&module_context->exchange, &module_context->link, in_data, out_data, data_length)) {
        return -1;
    }

    // same as in mio168_tick(), the response goes in the next frame
    bb3_tick();
    update_inputs();

    // the frame for the next exchange, zero filled after the fields
    // (BB3_FIELD_TAG_NONE) as in spi.c
    bb3_sim_build(&module_context->exchange, &module_context->link, data_length);

    return 0;
}

// Sync pulse: the readings taken by now are before it.
static void sync_pulse(void *module_context) {
    (void)module_context;
    uint64_t now_us = bb3_sim_time_us();
    take_readings(now_us);
    double position = (double)(now_us - rate_start_us) * adc_rate / 1e6;
    sync_pulse_fraction = (float)(position - floor(position));
    bb3_on_sync_pulse();
}

static bb3_module_library_t module_library = {
    .module_type = MODULE_TYPE,
    .name = "MIO168+ Sim",
    .create_module_context = create_module_context,
    .destroy_module_context = destroy_module_context,
    .transmit = transmit,
    .sync_pulse = sync_pulse
};

BB3_DLLEXPORT bb3_module_library_t *bb3_get_module_library() {
    return &module_library;
}
