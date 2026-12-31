/*
 * EEZ DIB MIO168+ firmware
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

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
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#include "../module.h"
#include "../hw.h"
#include "../afe3/ain.h"
#include "../readings.h"
#include "../funcgen.h"
#include "../module_fields.h"

// the helpers for the simulator libraries: the time, the module instance, the
// frame exchange, the EEPROM file
#include <bb3-module-sim.h>

// the picture of the front mask, made of front_mask.qoi by the build (CMakeLists.txt)
#include "front_mask_qoi.h"

////////////////////////////////////////////////////////////////////////////////
// Test settings
//
// Environment variables, for the tests (bb3_sim_get_env_number): NAME is
// MIO168PLUS for the module in any slot, MIO168PLUS_SLOT<n> for the module in
// slot n only (e.g. MIO168PLUS_SLOT3_ADC_PPM).
//   <NAME>_ADC_PPM      ADC clock error in ppm (the clocks of two modules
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
//   <NAME>_ADC_STOP_S    the ADC converts for this many seconds, then it stops
//                        for as long, and so on, default 0 - it never stops
//
// The faults on the Diagnostics page, default 0 - off. They change only what the
// diagnostics see (hw_get_diag), the EEPROM and the alarms:
//   <NAME>_NO_AFE        there is no AFE board
//   <NAME>_DIN_FAULT     1 no answer from the I/O expander of DIN, 2 it lost its
//                        configuration
//   <NAME>_DOUT_FAULT    no answer from the switch of DOUT
//   <NAME>_DAC_ALARM     the alarm of the DAC7760
//   <NAME>_AFE_FAULT     bits: 1 no answer from the I/O expander of the AFE3+, 2 no
//                        answer from its relay driver
//   <NAME>_AMPLIFIER_FAULT  bits: the fault outputs of the isolated amplifiers of 1
//                        AIN1, 2 AIN2
//   <NAME>_ADC_FAULT     1 the ADC doesn't take its registers, 2 it is started again
//                        all the time
//   <NAME>_EEPROM_FAULT  1 no answer from the EEPROM, 2 it doesn't write
//   <NAME>_VDDA          the supply of the MCU in V, default 3.3
//   <NAME>_CRASH         the firmware crashed before the start

static double adc_ppm;
static double test_sine_hz;
static double test_din_hz;
static double adc_stop_s;

static struct {
    bool no_afe;
    int din;
    bool dout;
    bool dac_alarm;
    int afe;
    int amplifiers;
    int adc;
    int eeprom;
    float vdda;
    bool crash;
} faults;

static void read_faults(void) {
    faults.no_afe = bb3_sim_get_env_number("_NO_AFE") != 0;
    faults.din = (int)bb3_sim_get_env_number("_DIN_FAULT");
    faults.dout = bb3_sim_get_env_number("_DOUT_FAULT") != 0;
    faults.dac_alarm = bb3_sim_get_env_number("_DAC_ALARM") != 0;
    faults.afe = (int)bb3_sim_get_env_number("_AFE_FAULT");
    faults.amplifiers = (int)bb3_sim_get_env_number("_AMPLIFIER_FAULT");
    faults.adc = (int)bb3_sim_get_env_number("_ADC_FAULT");
    faults.eeprom = (int)bb3_sim_get_env_number("_EEPROM_FAULT");
    faults.vdda = (float)bb3_sim_get_env_number("_VDDA");
    faults.crash = bb3_sim_get_env_number("_CRASH") != 0;
}

////////////////////////////////////////////////////////////////////////////////
// Simulated hardware: replaces the STM32 drivers (the files CMakeLists.txt
// doesn't list: afe3/adc.c, the AFE3 IOEXP and relay driver, DIN, DOUT, the
// DACs, the PWM and function generator timers, the IO lock, the EEPROM), the
// logic is the same as in the firmware.
//
// The state is in global variables, so one library is one MIO168+. For a
// second MIO168+ the simulator loads a copy of the library, which gets
// another slot and so its own EEPROM file.

uint32_t hw_tick_ms(void) {
    return (uint32_t)(bb3_sim_time_us() / 1000U);
}

void hw_delay_ms(uint32_t ms) {
#ifdef _WIN32
    Sleep(ms);
#else
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
#endif
}

// ADC PGA gains
static uint8_t adc_gain[AIN_NUM_CHANNELS] = { 1, 1, 1, 1 };

bool hw_adc_set_gain(uint8_t channel, uint8_t gain) {
    if (channel >= AIN_NUM_CHANNELS || !(gain == 1 || gain == 2 || gain == 4 || gain == 8 || gain == 12)) {
        return false;
    }
    adc_gain[channel] = gain;
    return true;
}

// IOEXP1: DIN, port 1 outputs; AFE3+ is detected (AFE_ID0 = 1, AFE_ID1 = 0), or no
// AFE (both 1), DAC alarm is low active
static uint8_t din_state;
static uint8_t ioexp1_outputs;

bool hw_din_read(uint8_t *state) {
    *state = din_state;
    return true;
}

bool hw_ioexp1_set_outputs(uint8_t outputs) {
    ioexp1_outputs = outputs & IOEXP1_OUTPUTS_MASK;
    return true;
}

bool hw_ioexp1_set_output(uint8_t output, bool on) {
    uint8_t outputs = hw_ioexp1_get_outputs();
    uint8_t new_outputs = on ? (uint8_t)(outputs | output) : (uint8_t)(outputs & ~output);
    return new_outputs == outputs || hw_ioexp1_set_outputs(new_outputs);
}

bool hw_ioexp1_get_output(uint8_t output) {
    return (hw_ioexp1_get_outputs() & output) != 0;
}

uint8_t hw_ioexp1_get_outputs(void) {
    return ioexp1_outputs;
}

bool hw_ioexp1_read_inputs(uint8_t *inputs) {
    *inputs = ioexp1_outputs | IOEXP1_AFE_ID0 | (faults.no_afe ? IOEXP1_AFE_ID1 : 0) | (faults.dac_alarm ? 0 : IOEXP1_DAC_ALARM);
    return true;
}

// DOUT
static uint8_t dout_state;

bool hw_dout_write(uint8_t state) {
    dout_state = state;
    return true;
}

uint8_t hw_dout_get(void) {
    return dout_state;
}

// AFE3 IOEXP and relay driver, DIAG inputs are low active
static uint8_t afe3_ioexp_outputs;
static uint8_t afe3_relay_outputs;

bool hw_afe3_ioexp_init(void) {
    afe3_ioexp_outputs = 0;
    return true;
}

bool hw_afe3_ioexp_set_outputs(uint8_t outputs) {
    afe3_ioexp_outputs = outputs;
    return true;
}

uint8_t hw_afe3_ioexp_get_outputs(void) {
    return afe3_ioexp_outputs;
}

bool hw_afe3_ioexp_read_diag(uint8_t *diag) {
    *diag = (faults.amplifiers & 1 ? 0 : AFE3_IOEXP_DIAG_1) | (faults.amplifiers & 2 ? 0 : AFE3_IOEXP_DIAG_2);
    return true;
}

bool hw_afe3_relay_init(void) {
    afe3_relay_outputs = 0;
    return true;
}

bool hw_afe3_relay_set_outputs(uint8_t outputs) {
    afe3_relay_outputs = outputs;
    return true;
}

uint8_t hw_afe3_relay_get_outputs(void) {
    return afe3_relay_outputs;
}

// EEPROM: kept in the file <instance name>-eeprom.bin in the current directory
// (the simulator directory), so the calibration survives restarts, e.g.
// mio168plus-slot3-eeprom.bin. Loaded in init, before cal_init.
static uint8_t eeprom_data[HW_EEPROM_SIZE];
static bb3_sim_eeprom_t eeprom;

bool hw_eeprom_read(uint16_t address, void *data, uint16_t size) {
    return faults.eeprom != 1 && bb3_sim_eeprom_read(&eeprom, address, data, size);
}

bool hw_eeprom_write(uint16_t address, const void *data, uint16_t size) {
    if (faults.eeprom == 1) {
        return false;
    }
    return faults.eeprom == 2 || bb3_sim_eeprom_write(&eeprom, address, data, size);
}

// The unique device ID, from the instance name, so the module in each slot
// has its own
void hw_get_unique_id(uint32_t id[3]) {
    bb3_sim_get_unique_id(id);
}

// DACs: the written registers are kept, the output values are looped back to
// the analog inputs (see get_input)
static uint16_t dac7760_regs_control[2];
static uint16_t dac7760_regs_data[2];
static uint16_t dac7563_codes[2];

bool hw_dac7760_write(uint8_t dac, uint8_t reg, uint16_t value) {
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

bool hw_dac7563_init(void) {
    return true;
}

bool hw_dac7563_write(uint8_t channel, uint16_t code) {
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

void hw_pwm_tim4_write(uint16_t prescaler, uint16_t period, uint32_t pulse1, uint32_t pulse2) {
    (void)prescaler;
    (void)period;
    (void)pulse1;
    (void)pulse2;
}

// IO lock: there is no sample interrupt, funcgen_on_sample is called from
// take_readings
void hw_io_lock(void) {
}

void hw_io_unlock(void) {
}

static bool funcgen_timer_enabled;

void hw_funcgen_tim7_enable(bool enable) {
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
// hw_adc_rate_switch_begin), the readings have the bits of
// hw_adc_get_raw_format.
static uint64_t adc_start_us;
static uint32_t adc_nominal_rate = AIN_READINGS_PER_SECOND;
static double adc_rate;
static uint64_t rate_start_us;
static uint32_t rate_start_seq;
static uint32_t reading_seq;
// <NAME>_ADC_STOP_S
static bool adc_stopped;
static float sync_pulse_fraction;
static uint64_t funcgen_samples;

// get_sync_position (streams.c): the readings taken, and the part of the
// reading in progress at the sync pulse (sync_pulse)
uint32_t hw_adc_get_conversion_count(void) {
    return reading_seq;
}

float hw_adc_get_conversion_fraction(void) {
    return sync_pulse_fraction;
}

// the readings taken since rate_start_seq by the time, 64 bits: the reading
// numbers wrap around
static uint64_t readings_since_rate_start(uint64_t time_us) {
    return (uint64_t)((double)(time_us - rate_start_us) * adc_rate / 1e6);
}

// the time of the reading n readings after rate_start_seq (seconds since
// adc_start_us)
static double reading_time(uint64_t n) {
    return (double)(rate_start_us - adc_start_us) / 1e6 + (double)n / adc_rate;
}

static void take_readings(uint64_t time_us);

bool hw_adc_rate_switch_begin(uint32_t rate, uint32_t *reading) {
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

void hw_adc_rate_switch_end(void) {
}

static bool adc_is_din_paused(void) {
    return adc_nominal_rate >= AIN_MAX_READINGS_PER_SECOND;
}

// as the ADS131E04: 24 bits at AIN_READINGS_PER_SECOND, 16 bits faster
bb3_sample_format_t hw_adc_get_raw_format(uint32_t rate) {
    return rate > AIN_READINGS_PER_SECOND ? BB3_SAMPLE_FORMAT_INT16 : BB3_SAMPLE_FORMAT_INT24;
}

static bool is_adc_stopped(uint64_t time_us) {
    return adc_stop_s > 0 && fmod((double)(time_us - adc_start_us) / 1e6, 2 * adc_stop_s) >= adc_stop_s;
}

// Takes the ADC readings (and the DIN state at the end of each window) up to
// the time, as the ADC interrupt (afe3/adc.c).
static void take_readings(uint64_t time_us) {
    if (is_adc_stopped(time_us)) {
        adc_stopped = true;
        return;
    }
    if (adc_stopped) {
        // started again as by board_io_reset, the reading numbers go on
        adc_stopped = false;
        ain_restore();
        rate_start_us = time_us;
        rate_start_seq = reading_seq;
        readings_on_adc_start();
    }

    uint64_t readings = readings_since_rate_start(time_us);
    uint32_t seq_end = rate_start_seq + (uint32_t)readings;

    if (seq_end - reading_seq > READINGS_RING_SIZE) {
        // e.g. the simulator was paused, only the newest are kept anyway (the
        // readings meanwhile are lost)
        reading_seq = seq_end - READINGS_RING_SIZE;
        funcgen_samples = (uint64_t)(reading_time(readings - READINGS_RING_SIZE) * FUNCGEN_SAMPLE_RATE);
    }

    for (; reading_seq != seq_end; reading_seq++) {
        double seconds = reading_time(readings - (seq_end - reading_seq));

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
            if (hw_adc_get_raw_format(adc_nominal_rate) == BB3_SAMPLE_FORMAT_INT16) {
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

// The readings so far to the AIN samples and the field sample streams
// (readings_tick of the main loop).
static void update_inputs(void) {
    take_readings(bb3_sim_time_us());
    readings_tick();
}

////////////////////////////////////////////////////////////////////////////////
// Diagnostics (diag.c)

// the passes of the main loop (transmit)
static struct {
    uint64_t last_us;
    uint64_t period_start_us;
    uint32_t count;
    uint32_t longest_us;
    uint32_t per_second;
    uint32_t last_longest_us;
} loop;

static void count_loop(void) {
    uint64_t now_us = bb3_sim_time_us();
    uint32_t us = (uint32_t)(now_us - loop.last_us);
    loop.last_us = now_us;
    loop.count++;
    if (us > loop.longest_us) {
        loop.longest_us = us;
    }
    if (now_us - loop.period_start_us >= 1000000U) {
        loop.per_second = (uint32_t)((uint64_t)loop.count * 1000000U / (now_us - loop.period_start_us));
        loop.last_longest_us = loop.longest_us;
        loop.period_start_us = now_us;
        loop.count = 0;
        loop.longest_us = 0;
    }
}

void hw_get_diag(hw_diag_t *diag) {
    static uint32_t num_adc_restarts;

    memset(diag, 0, sizeof(*diag));
    diag->din_ok = faults.din == 0;
    diag->din_conf = faults.din == 1 ? 0 : faults.din == 2 ? 0xFF3F : 0xFF38;
    diag->dac_alarm = faults.dac_alarm;
    diag->dout_ok = !faults.dout;
    if (ain_is_afe_present()) {
        diag->afe_ioexp_ok = !(faults.afe & 1);
        diag->afe_ioexp_conf = diag->afe_ioexp_ok ? 0xC03F : 0;
        diag->afe_relays_ok = !(faults.afe & 2);
        diag->amplifier_faults = diag->afe_ioexp_ok ? (uint8_t)faults.amplifiers : 0;
    }
    diag->adc_failed = faults.adc == 1;
    diag->adc_restarts = faults.adc == 2 ? ++num_adc_restarts : 0;
    diag->vdda = faults.vdda > 0 ? faults.vdda : 3.3f;
    diag->temperature = 43.0f;
    if (faults.crash) {
        diag->reset = HW_RESET_CRASH;
        diag->pc = 0x08001234;
        diag->lr = 0x08005678;
        diag->fault = 0x00008200;
    }
    diag->loops_per_second = loop.per_second;
    diag->longest_loop_us = loop.last_longest_us;
}

////////////////////////////////////////////////////////////////////////////////
// Module library

// The link with BB3+ (protocol.c, bb3-module.h), and the frame to be sent in
// the next exchange, built in the previous one, with the frame limit
// (<NAME>_FRAME_LIMIT). A library is one module, so they are global.
static struct {
    bb3_sim_exchange_t exchange;
    bb3_link_t link;
    uint8_t field_versions[MODULE_NUM_FIELDS];
    bb3_stream_link_state_t stream_states[NUM_STREAMS];
} sim_link;

static bool init(const bb3_sim_board_t *board, int slot_index) {
    bb3_sim_instance_init("mio168plus", board, slot_index);

    memset(&sim_link, 0, sizeof(sim_link));
    bb3_link_init(&sim_link.link, sim_link.field_versions, MODULE_NUM_FIELDS, sim_link.stream_states, NUM_STREAMS);

    adc_ppm = bb3_sim_get_env_number("_ADC_PPM");
    test_sine_hz = bb3_sim_get_env_number("_TEST_SINE_HZ");
    test_din_hz = bb3_sim_get_env_number("_TEST_DIN_HZ");
    adc_stop_s = bb3_sim_get_env_number("_ADC_STOP_S");
    read_faults();
    double frame_limit = bb3_sim_get_env_number("_FRAME_LIMIT");
    if (frame_limit > 0) {
        sim_link.exchange.frame_limit = (uint32_t)frame_limit;
    }
    if (adc_ppm != 0 || test_sine_hz != 0 || test_din_hz != 0 || frame_limit != 0) {
        printf("%s: ADC clock error %g ppm, test sine %g Hz, test DIN %g Hz, frame limit %g\n", bb3_sim_instance_name, adc_ppm, test_sine_hz, test_din_hz, frame_limit);
    }

    // the EEPROM file of this instance, before cal_init reads it
    bb3_sim_eeprom_init(&eeprom, eeprom_data, sizeof(eeprom_data));

    adc_start_us = bb3_sim_time_us();
    adc_nominal_rate = AIN_READINGS_PER_SECOND;
    adc_rate = AIN_READINGS_PER_SECOND * (1.0 + adc_ppm * 1e-6);
    rate_start_us = adc_start_us;
    rate_start_seq = 0;
    reading_seq = 0;
    adc_stopped = false;
    funcgen_samples = 0;
    memset(&loop, 0, sizeof(loop));
    loop.last_us = adc_start_us;
    loop.period_start_us = adc_start_us;

    // the inputs and outputs and the runtime, as on the board (board_init)
    return module_init();
}

static int transmit(const uint8_t *in_data, uint8_t *out_data, int data_length) {
    // the readings with the settings before the received frame
    update_inputs();

    // out_data gets the frame built in the previous exchange, the runtime the
    // received frame
    if (!bb3_sim_receive(&sim_link.exchange, &sim_link.link, in_data, out_data, data_length)) {
        return -1;
    }

    // main loop of the firmware (board_tick), the response goes in the next
    // frame
    count_loop();
    take_readings(bb3_sim_time_us());
    module_tick();

    // the frame for the next exchange, zero filled after the records
    // (BB3_RECORD_TAG_NONE) as in spi.c
    bb3_sim_build(&sim_link.exchange, &sim_link.link, data_length);

    return 0;
}

// Sync pulse: the readings taken by now are before it.
static void sync_pulse(void) {
    uint64_t now_us = bb3_sim_time_us();
    take_readings(now_us);
    double position = (double)(now_us - rate_start_us) * adc_rate / 1e6;
    sync_pulse_fraction = (float)(position - floor(position));
    bb3_sync_on_pulse();
}

// The front mask, it has no LEDs
static const bb3_sim_front_t front = {
    .width = 1,
    .mask = front_mask_qoi,
    .mask_size = sizeof(front_mask_qoi)
};

static bb3_module_library_t module_library = {
    .module_type = MODULE_INFO_TYPE,
    .name = "MIO168+ Sim",
    .init = init,
    .transmit = transmit,
    .sync_pulse = sync_pulse,
    .front = &front
};

BB3_DLLEXPORT bb3_module_library_t *bb3_get_module_library() {
    return &module_library;
}
