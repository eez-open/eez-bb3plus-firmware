/*
 * EEZ DIB DCP405+ firmware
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
DCP405+ firmware as a dynamic library for the BB3+ simulator.

The part of the STM32 firmware that doesn't depend on the STM32 HAL is reused
as is (see simulator/CMakeLists.txt), while the hardware (IOEXP, DAC, ADC,
EEPROM, SPI, USB, ...) is replaced by this file: the hw_... functions of
channel.h with a simple model of the power stage, glued to the module library
interface (bb3-module-library.h). The simulated mainboard has the load.

Each transmit() is one SPI frame exchange. As on the real SPI link, the frame
sent to BB3+ was built before the frame from BB3+ was received (the response
to a frame is in the next exchange), BB3+ relies on it, e.g. it ignores the
response to the assets request frame.
*/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../module.h"
#include "../channel.h"
#include "../hw.h"
#include "../dac_output.h"
#include "../module_scpi.h"

// the helpers for the simulator libraries: the time, the module instance, the
// frame exchange, the EEPROM file
#include <bb3-module-sim.h>

// the picture of the front mask, made of front_mask.qoi by the build (CMakeLists.txt)
#include "front_mask_qoi.h"

// The resistor on the output (SIMUlator:LOAD), 0 is a short circuit, INFINITY an
// open circuit. The simulator has other loads too.
#define LOAD_OHM_MIN 0.0f
#define LOAD_OHM_MAX 10000000.0f
#define LOAD_OHM_DEF 10.0f

// SIMUlator:TEMPerature, the temperature of the power stage
#define TEMPERATURE_MIN -100.0f
#define TEMPERATURE_MAX 200.0f
#define TEMPERATURE_DEF 25.0f
static float sim_temperature = TEMPERATURE_DEF;

// SIMUlator:PWRGood, the PWRGOOD signal of the pre-regulator, false is a
// power fault
static bool sim_power_good = true;

// SIMUlator:EXTernal:VOLTage, an external source on the output terminals,
// measured while the output is off
#define EXTERNAL_VOLTAGE_MIN 0.0f
#define EXTERNAL_VOLTAGE_MAX 60.0f
#define EXTERNAL_VOLTAGE_DEF 0.0f
static float sim_external_voltage = EXTERNAL_VOLTAGE_DEF;

// SIMUlator:VOLTage:PROGram:EXTernal, the voltage on the remote programming
// input (RProg), 2.5 V is the full scale of the DACs
#define RPROG_VOLTAGE_MIN 0.0f
#define RPROG_VOLTAGE_MAX 5.0f
#define RPROG_VOLTAGE_DEF 0.0f
#define RPROG_FULL_SCALE 2.5f
static float sim_rprog_voltage = RPROG_VOLTAGE_DEF;

// The current the down programmer sinks at most (a value chosen for the simulator).
#define DOWN_PROGRAMMER_I_MAX 1.0f

// C104 of the post-regulator. It is after the current shunt (R88), so I_MON has its
// charging current.
#define OUTPUT_CAPACITANCE 33e-6f

// The HW OVP comparator compares U_MON through a 0.33k / 10k divider with the U DAC:
// it fires when the output is 3.3 % above the voltage the DAC sets, and 27 mV more for
// the GND offset (0.8267 V) of both.
#define HW_OVP_LEVEL_FACTOR 1.033f
#define HW_OVP_LEVEL_OFFSET 0.027f

// Raw ADC readings kept for the field sample streams, 1 s at 128 kSPS
#define RAW_RING_SIZE (1U << 17)

// DAC tick period, see DAC_TICK_PERIOD_SEC
#define DAC_TICK_PERIOD_US 200U

////////////////////////////////////////////////////////////////////////////////
// Time

static uint64_t start_us;

uint32_t hw_tick_ms(void) {
    return (uint32_t)((bb3_sim_time_us() - start_us) / 1000U);
}

uint32_t hw_tick_us(void) {
    return (uint32_t)(bb3_sim_time_us() - start_us);
}

////////////////////////////////////////////////////////////////////////////////
// Test settings
//
// Environment variables, for the tests (bb3_sim_get_env_number): NAME is
// DCP405PLUS for the module in any slot, DCP405PLUS_SLOT<n> for the module in
// slot n only (e.g. DCP405PLUS_SLOT2_ADC_PPM).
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
//   <NAME>_U_OFFSET      the power stage outputs this many volts more than
//                        set (a module that pushes more than its share in a
//                        coupled pair, the balancing), default 0
//
// The faults on the Diagnostics page, default 0 - off. They change only what the
// diagnostics see (hw_get_diag), the temperature and the EEPROM:
//   <NAME>_IOEXP_FAULT   1 no answer from the I/O expander, 2 it lost its
//                        configuration
//   <NAME>_SENSOR_FAULT  no answer from the temperature sensor: no temperature
//   <NAME>_ADC_FAULT     1 no answer from the ADC, 2 its capture is restarted all
//                        the time
//   <NAME>_EEPROM_FAULT  1 no answer from the EEPROM, 2 it doesn't write
//   <NAME>_FUSE          1 the board detects an open output fuse (r4B5), 2 and the
//                        fuse is open
//   <NAME>_VDDA          the supply of the MCU in V, default 3.3
//   <NAME>_CLOCK         hw_clock_t, 1 the 10 MHz clock of BB3+ (r4B5), 2 the internal
//                        oscillator instead of it
//   <NAME>_CRASH         the firmware crashed before the start

static double adc_ppm;
static double test_sine_hz;
static uint32_t raw_kept = RAW_RING_SIZE;
static float u_offset;

static struct {
    int ioexp;
    bool sensor;
    int adc;
    int eeprom;
    int fuse;
    float vdda;
    int clock;
    bool crash;
} faults;

static void read_faults(void) {
    faults.ioexp = (int)bb3_sim_get_env_number("_IOEXP_FAULT");
    faults.sensor = bb3_sim_get_env_number("_SENSOR_FAULT") != 0;
    faults.adc = (int)bb3_sim_get_env_number("_ADC_FAULT");
    faults.eeprom = (int)bb3_sim_get_env_number("_EEPROM_FAULT");
    faults.fuse = (int)bb3_sim_get_env_number("_FUSE");
    faults.vdda = (float)bb3_sim_get_env_number("_VDDA");
    faults.clock = (int)bb3_sim_get_env_number("_CLOCK");
    faults.crash = bb3_sim_get_env_number("_CRASH") != 0;
}

////////////////////////////////////////////////////////////////////////////////
// Simulated hardware
//
// State is shared by all the module instances of the library, i.e. one
// simulated DCP405+ per library (a copy of the library for each slot).

static struct {
    // the codes the DACs output, written by the DAC tick (update_model)
    uint16_t u_dac;
    uint16_t i_dac;

    bool output_enabled;
    bool dp_disabled; // hw_set_dp_enable
    bool coupled_led; // hw_set_coupled_led: the output LED would be red
    uint8_t current_range;
    bool ovp_enabled;
    float ovp_level; // of the comparator
    bool ovp_fault;  // latched until hw_take_ovp_fault
    bool remote_sense;
    uint8_t rprog; // CH_RPROG_..., the switch that is on

    // power stage output
    float u_out;
    float i_out;
    bool cc;
    bool cv;
} hw;

// time up to which the DAC ticks are done
static uint64_t last_update_us;

// last_update_us at the last module_tick. On the board the main loop runs all the time, here
// it can be held up, e.g. the PC is busy. Then the module can't switch HW OVP in time for a
// falling edge of a waveform (WAVEFORM_LOOK_AHEAD_MS in channel.c), so the comparator is
// simulated only this long after module_tick.
#define OVP_MAX_HELD_UP_US 5000
static uint64_t module_tick_us;

// ADC readings are "captured" at the ADC rate (with the clock error) since the
// start, the raw readings taken up to the last DAC tick are in raw_ring,
// raw_write_seq is the number of them. The rate is adc_nominal_rate since the
// reading rate_start_seq (at rate_start_us, see
// hw_mon_rate_switch_begin).
static uint32_t adc_nominal_rate;
static double adc_rate;
static uint64_t rate_start_us;
static uint32_t rate_start_seq;
static int32_t raw_ring[RAW_RING_SIZE][2];
static uint32_t raw_write_seq;
static uint32_t mon_read_seq;

static void set_adc_rate(uint32_t rate, uint64_t time_us, uint32_t seq) {
    adc_nominal_rate = rate;
    adc_rate = channel_mon_exact_rate(rate) * (1.0 + adc_ppm * 1e-6);
    rate_start_us = time_us;
    rate_start_seq = seq;
}

// How long the U DAC was 0 at the last output enable: the control loop needs the
// time after a remote programming value (channel.c release_rprog_dac), it is not
// simulated
static uint64_t u_dac_above_0_us;
static uint32_t oe_u_dac_0_us;

void hw_set_output_enable(bool enable) {
    if (enable) {
        oe_u_dac_0_us = dac_get_value(CH_RESOURCE_U) == 0 ? (uint32_t)(bb3_sim_time_us() - u_dac_above_0_us) : 0;
    }
    hw.output_enabled = enable;
}

void hw_set_dp_enable(bool enable) {
    hw.dp_disabled = !enable;
}

void hw_set_coupled_led(bool coupled) {
    hw.coupled_led = coupled;
}

// the ~DIB_FAULT line of the simulated board (shared by the slots)
void hw_set_dib_fault(bool pull_low) {
    bb3_sim_board->set_dib_fault(bb3_sim_slot_index, pull_low);
}

bool hw_take_dib_fault_edge(void) {
    return bb3_sim_board->take_dib_fault_edge(bb3_sim_slot_index);
}

// The largest current the I DAC code asked for at a current range switch with
// the output on, since the last DIAG:INFO:ADC?: the DAC has its new code before
// the switch to the 5 A range (channel.c set_hw_current_range)
static float range_switch_i_max;

void hw_set_current_range(uint8_t range) {
    if (range != hw.current_range && hw.output_enabled) {
        float i = hw.i_dac * channel_i_dac_full_scale(range) / CH_DAC_MAX;
        if (i > range_switch_i_max) {
            range_switch_i_max = i;
        }
    }
    hw.current_range = range;
}

// Both switches off (the output is off): read in the 5 A range, as channel.c
// converts the readings then (mon_range).
void hw_set_current_range_off(void) {
    hw.current_range = CH_CURRENT_RANGE_HIGH;
}

uint16_t hw_get_u_dac(void) {
    return hw.u_dac;
}

// the DAC ticks are done in update_model
void hw_write_i_dac_now(void) {
    hw.i_dac = dac_get_value(CH_RESOURCE_I);
}

// update_model runs in the thread that sets the DAC state
void hw_lock_dac_tick(void) {
}

void hw_unlock_dac_tick(void) {
}

void hw_set_ovp_enable(bool enable) {
    hw.ovp_enabled = enable;
}

void hw_set_remote_sense(bool enable) {
    hw.remote_sense = enable;
}

void hw_set_remote_programming(uint8_t rprog) {
    hw.rprog = rprog;
}

bool hw_is_cc_active(void) {
    return hw.cc;
}

bool hw_is_cv_active(void) {
    return hw.cv;
}

bool hw_is_power_good(void) {
    return sim_power_good;
}

bool hw_is_rsense_error(void) {
    return false;
}

bool hw_take_ovp_fault(void) {
    bool fault = hw.ovp_fault;
    hw.ovp_fault = false;
    return fault;
}

bool hw_is_test_ok(void) {
    return true;
}

// position of the time in the ADC readings, the integer part is the number of
// the readings taken by then
static double adc_position_at(uint64_t time_us) {
    return rate_start_seq + (double)(time_us - rate_start_us) * adc_rate / 1e6;
}

// the readings taken since rate_start_seq by the time, 64 bits: the reading
// numbers wrap around
static uint64_t adc_readings_since_rate_start(uint64_t time_us) {
    return (uint64_t)((double)(time_us - rate_start_us) * adc_rate / 1e6);
}

static uint32_t adc_seq_at(uint64_t time_us) {
    return rate_start_seq + (uint32_t)adc_readings_since_rate_start(time_us);
}

// Takes the ADC readings up to the time with the current output values.
static void take_adc_readings(uint64_t time_us) {
    uint64_t readings = adc_readings_since_rate_start(time_us);
    uint32_t seq = rate_start_seq + (uint32_t)readings;
    if (seq - raw_write_seq > RAW_RING_SIZE) {
        // only the newest are kept anyway
        raw_write_seq = seq - RAW_RING_SIZE;
    }

    int32_t i_raw = (int32_t)(hw.i_out / channel_i_mon_full_scale(hw.current_range) * CH_MON_RAW_MAX);
    // the ADC saturates at the full scale (e.g. an external voltage above it)
    float u_out = fmaxf(-CH_U_MON_FULL_SCALE, fminf(hw.u_out, CH_U_MON_FULL_SCALE));
    int32_t u_raw = (int32_t)(u_out / CH_U_MON_FULL_SCALE * CH_MON_RAW_MAX);
    for (; raw_write_seq != seq; raw_write_seq++) {
        if (test_sine_hz > 0) {
            // the reading raw_write_seq is this many after rate_start_seq
            uint64_t n = readings - (seq - raw_write_seq);
            double t = ((double)rate_start_us + (double)n * 1e6 / adc_rate) / 1e6;
            double u = 10.0 + 5.0 * sin(2 * 3.141592653589793 * test_sine_hz * fmod(t, 1000.0 / test_sine_hz));
            u_raw = (int32_t)(u / CH_U_MON_FULL_SCALE * CH_MON_RAW_MAX);
        }
        raw_ring[raw_write_seq % RAW_RING_SIZE][0] = u_raw;
        raw_ring[raw_write_seq % RAW_RING_SIZE][1] = i_raw;
    }
}

// Average of the raw readings taken since the last call.
bool hw_read_mon(float *u_mon, float *i_mon) {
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
    return true;
}

uint32_t hw_mon_reading_rate(void) {
    return adc_nominal_rate;
}

static void update_model(void);

bool hw_mon_rate_switch_begin(uint32_t rate, uint32_t *reading) {
    if (!(channel_mon_exact_rate(rate) > 0)) {
        return false;
    }
    // the readings so far at the old rate, from the last DAC tick on at the
    // new one
    update_model();
    set_adc_rate(rate, last_update_us, raw_write_seq);
    *reading = raw_write_seq;
    return true;
}

void hw_mon_rate_switch_end(void) {
}

uint32_t hw_mon_readings_taken(void) {
    return raw_write_seq;
}

uint32_t hw_mon_oldest_reading(void) {
    return raw_write_seq - raw_kept;
}

bool hw_get_mon_reading(uint32_t reading, int32_t *u_raw, int32_t *i_raw) {
    if (raw_write_seq - reading - 1 >= raw_kept) {
        return false;
    }
    *u_raw = raw_ring[reading % RAW_RING_SIZE][0];
    *i_raw = raw_ring[reading % RAW_RING_SIZE][1];
    return true;
}

bool hw_read_temperature(float *temperature) {
    *temperature = sim_temperature;
    return !faults.sensor;
}

// from the instance name, so the module in each slot has its own
void hw_get_unique_id(uint32_t id[3]) {
    bb3_sim_get_unique_id(id);
}

// The switch of the remote programming gives the control loop the input only while the
// DAC value is above it (a comparator for each value), its LED is on then: RPV or RPC.
static bool is_rprog_switch_on(uint8_t rprog) {
    uint16_t dac = rprog == CH_RPROG_VOLTAGE ? hw.u_dac : hw.i_dac;
    return hw.rprog == rprog && dac / CH_DAC_MAX > sim_rprog_voltage / RPROG_FULL_SCALE;
}

void hw_diag_adc_lines(diag_line_t line, void *ctx) {
    char buffer[48];
    snprintf(buffer, sizeof(buffer), "ADC_RATE=%lu SPS", (unsigned long)adc_nominal_rate);
    line(ctx, buffer);
    snprintf(buffer, sizeof(buffer), "RANGE_SWITCH_I_MAX=%g A", range_switch_i_max);
    line(ctx, buffer);
    range_switch_i_max = 0;
    snprintf(buffer, sizeof(buffer), "LED_RPV=%d LED_RPC=%d", is_rprog_switch_on(CH_RPROG_VOLTAGE), is_rprog_switch_on(CH_RPROG_CURRENT));
    line(ctx, buffer);
    snprintf(buffer, sizeof(buffer), "OE_U_DAC_0=%lu us", (unsigned long)oe_u_dac_0_us);
    line(ctx, buffer);
}

// the CPU load is not measured and there are no chips in the simulator
void hw_diag_cpu_lines(diag_line_t line, void *ctx) {
    line(ctx, "CPU=NOT_MEASURED");
}

void hw_diag_regs_lines(diag_line_t line, void *ctx) {
    line(ctx, "TMP126=SIMULATED");
    line(ctx, "IOEXP=SIMULATED");
}

////////////////////////////////////////////////////////////////////////////////
// Diagnostics (diag.c). SIMUlator:PWRGood makes only PWRGOOD low, the chips of the
// isolated side still answer.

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
    diag->ioexp_ok = faults.ioexp == 0;
    diag->ioexp_conf = faults.ioexp == 1 ? 0 : faults.ioexp == 2 ? 0xFFFFFF : 0x00003F;
    diag->ioexp_conf_written = 0x00003F;
    diag->power_good = diag->ioexp_ok && sim_power_good;
    diag->sensor_ok = !faults.sensor;
    diag->sensor_id = faults.sensor ? 0 : 0x126;
    diag->fuse_detection = faults.fuse != 0;
    diag->fuse_open = faults.fuse == 2;
    diag->adc_failed = faults.adc == 1;
    diag->adc_rate = adc_nominal_rate;
    diag->adc_restarts = faults.adc == 2 ? ++num_adc_restarts : 0;
    diag->vdda = faults.vdda > 0 ? faults.vdda : 3.3f;
    diag->temperature = 41.0f;
    diag->clock = (hw_clock_t)faults.clock;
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
// EEPROM: kept in the file <instance name>-eeprom.bin (e.g.
// dcp405plus-slot1-eeprom.bin) in the current directory (the BB3+ simulator
// directory), loaded when the module context is created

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

////////////////////////////////////////////////////////////////////////////////
// Power stage model

// Output of the power stage for the DAC values at the time last_update_us. The
// simulated mainboard (bb3_sim_board) computes it, from the power stages of all the
// slots, the loads and the coupling relays.
static void update_power_stage(void) {
    float u_set = hw.u_dac * CH_U_DAC_FULL_SCALE / CH_DAC_MAX;
    float i_set = hw.i_dac * channel_i_dac_full_scale(hw.current_range) / CH_DAC_MAX;

    // remote programming: the switch of the value gives the loop the lower of
    // the DAC value and the input
    float rprog = sim_rprog_voltage / RPROG_FULL_SCALE;
    if (hw.rprog == CH_RPROG_VOLTAGE) {
        u_set = fminf(u_set, rprog * CH_U_DAC_FULL_SCALE);
    } else if (hw.rprog == CH_RPROG_CURRENT) {
        i_set = fminf(i_set, rprog * channel_i_dac_full_scale(hw.current_range));
    }

    // With the output off the down programmer doesn't follow the set voltage: it discharges
    // the output to 0, also while the U DAC is held up (channel.c rprog_dac_tick).
    if (!hw.output_enabled) {
        u_set = 0;
    }

    bb3_sim_power_stage_t stage = {
        .output_enabled = hw.output_enabled,
        .u_set = u_set + u_offset,
        .i_set = i_set,
        .i_sink_max = hw.dp_disabled ? 0.0f : DOWN_PROGRAMMER_I_MAX,
        .remote_sense = hw.remote_sense,
        .output_capacitance = OUTPUT_CAPACITANCE,
    };
    bb3_sim_board->set_power_stage(bb3_sim_slot_index, &stage);
    bb3_sim_power_point_t point;
    bb3_sim_board->get_power_point(bb3_sim_slot_index, last_update_us, &point);
    hw.u_out = point.u;
    hw.i_out = point.i;
    hw.cc = point.cc;
    hw.cv = point.cv;
    // With coupled modules the point can be older than the DAC value. The comparator gets the
    // DAC value at once when it rises; when it falls the output of the point is still the old one.
    hw.ovp_level = (fmaxf(point.u_set, stage.u_set) - u_offset) * HW_OVP_LEVEL_FACTOR + HW_OVP_LEVEL_OFFSET;
}

// The power stage output and, while the output is off, the voltage of the
// external source on the terminals (SIMUlator:EXTernal:VOLTage). The source
// is ideal, so the down programmer, while it is on, sinks its maximum from it
// (channel.c turns it off after a few seconds). While the output is on the
// source is not simulated.
static void update_terminals(void) {
    update_power_stage();
    if (!hw.output_enabled && sim_external_voltage > 0) {
        hw.u_out = sim_external_voltage;
        hw.i_out = hw.dp_disabled ? 0 : -DOWN_PROGRAMMER_I_MAX;
        hw.cc = false;
        hw.cv = false;
    }
}

// The output, with the HW OVP comparator: when it fires, the hardware turns the
// output off. The crowbar is not simulated: the load is not shorted.
static void update_output(void) {
    update_terminals();
    if (hw.ovp_enabled && hw.u_out > hw.ovp_level && last_update_us - module_tick_us <= OVP_MAX_HELD_UP_US) {
        hw.ovp_fault = true;
        if (hw.output_enabled) {
            hw.output_enabled = false;
            update_terminals();
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// SIMUlator commands, on the board they are an undefined header (hw/scpi_simulator.c)

// The load of the slot is on the simulated mainboard: it stays when the module
// restarts.
static void set_load(float ohm) {
    bb3_sim_board->set_load(bb3_sim_slot_index, ohm);
}

bb3_scpi_result_t scpi_cmd_simulatorLoad(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t resistance) {
    (void)channel;
    switch (resistance.special) {
    case BB3_SCPI_NUMBER_VALUE:
        if (resistance.value < LOAD_OHM_MIN || resistance.value > LOAD_OHM_MAX) {
            bb3_scpi_error_push(req, BB3_SCPI_ERROR_DATA_OUT_OF_RANGE);
            return BB3_SCPI_RESULT_ERROR;
        }
        set_load((float)resistance.value);
        break;
    case BB3_SCPI_NUMBER_MIN:
        set_load(LOAD_OHM_MIN);
        break;
    case BB3_SCPI_NUMBER_MAX:
        set_load(LOAD_OHM_MAX);
        break;
    case BB3_SCPI_NUMBER_DEF:
        set_load(LOAD_OHM_DEF);
        break;
    case BB3_SCPI_NUMBER_INF:
        set_load(INFINITY);
        break;
    default:
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return BB3_SCPI_RESULT_ERROR;
    }
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_simulatorLoadQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    (void)channel;
    // NAN if the load is not a resistor
    float load = bb3_sim_board->get_load(bb3_sim_slot_index);
    if (value) {
        if (value->special == BB3_SCPI_NUMBER_MIN) {
            load = LOAD_OHM_MIN;
        } else if (value->special == BB3_SCPI_NUMBER_MAX) {
            load = LOAD_OHM_MAX;
        } else if (value->special == BB3_SCPI_NUMBER_DEF) {
            load = LOAD_OHM_DEF;
        } else {
            bb3_scpi_error_push(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return BB3_SCPI_RESULT_ERROR;
        }
    }
    return bb3_scpi_result_number(req, load);
}

bb3_scpi_result_t scpi_cmd_simulatorTemperature(bb3_scpi_req_t *req, bb3_scpi_number_t temperature, bb3_scpi_channel_list_t sensor) {
    if (!bb3_scpi_check_channel(req, sensor, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_get_number(req, &temperature, &sim_temperature, TEMPERATURE_MIN, TEMPERATURE_MAX, TEMPERATURE_DEF, 0) ? BB3_SCPI_RESULT_OK : BB3_SCPI_RESULT_ERROR;
}

bb3_scpi_result_t scpi_cmd_simulatorTemperatureQ(bb3_scpi_req_t *req, bb3_scpi_channel_list_t sensor) {
    if (!bb3_scpi_check_channel(req, sensor, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_number(req, sim_temperature);
}

// channel_tick reads it, as on the module
bb3_scpi_result_t scpi_cmd_simulatorPwrgood(bb3_scpi_req_t *req, uint8_t channel, bool state) {
    (void)req;
    (void)channel;
    sim_power_good = state;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_simulatorPwrgoodQ(bb3_scpi_req_t *req, uint8_t channel) {
    (void)channel;
    return bb3_scpi_result_bool(req, sim_power_good);
}

bb3_scpi_result_t scpi_cmd_simulatorExternalVoltage(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t voltage) {
    (void)channel;
    if (!bb3_scpi_get_number(req, &voltage, &sim_external_voltage, EXTERNAL_VOLTAGE_MIN, EXTERNAL_VOLTAGE_MAX, EXTERNAL_VOLTAGE_DEF, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    update_output();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_simulatorExternalVoltageQ(bb3_scpi_req_t *req, uint8_t channel) {
    (void)channel;
    return bb3_scpi_result_number(req, sim_external_voltage);
}

bb3_scpi_result_t scpi_cmd_simulatorVoltageProgramExternal(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t voltage) {
    (void)channel;
    if (!bb3_scpi_get_number(req, &voltage, &sim_rprog_voltage, RPROG_VOLTAGE_MIN, RPROG_VOLTAGE_MAX, RPROG_VOLTAGE_DEF, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    update_output();
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_simulatorVoltageProgramExternalQ(bb3_scpi_req_t *req, uint8_t channel) {
    (void)channel;
    return bb3_scpi_result_number(req, sim_rprog_voltage);
}

// Advances the DAC output (ramps, waveforms) by the DAC ticks that should have
// happened since the last update, the output of the power stage follows each
// tick and the ADC readings are taken with it.
static void update_model(void) {
    uint64_t now_us = bb3_sim_time_us();

    uint64_t elapsed_us = now_us - last_update_us;
    // don't spin for too long if BB3+ didn't talk to us for a while
    if (elapsed_us > 10000000U) {
        last_update_us = now_us - 10000000U;
        elapsed_us = 10000000U;
    }
    uint32_t ticks = (uint32_t)(elapsed_us / DAC_TICK_PERIOD_US);

    for (uint32_t i = 0; i < ticks; i++) {
        dac_compute_values(&hw.u_dac, &hw.i_dac);
        last_update_us += DAC_TICK_PERIOD_US;
        if (hw.u_dac > 0) {
            u_dac_above_0_us = last_update_us;
        }
        update_output();
        take_adc_readings(last_update_us);
    }

    // the output enable, current range, ... change between the ticks
    update_output();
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
    bb3_sim_instance_init("dcp405plus", board, slot_index);
    memset(&sim_link, 0, sizeof(sim_link));
    bb3_link_init(&sim_link.link, sim_link.field_versions, MODULE_NUM_FIELDS, sim_link.stream_states, NUM_STREAMS);
    adc_ppm = bb3_sim_get_env_number("_ADC_PPM");
    test_sine_hz = bb3_sim_get_env_number("_TEST_SINE_HZ");
    u_offset = (float)bb3_sim_get_env_number("_U_OFFSET");
    read_faults();
    double frame_limit = bb3_sim_get_env_number("_FRAME_LIMIT");
    sim_link.exchange.frame_limit = frame_limit > 0 && frame_limit < BB3_SIM_FRAME_SIZE ? (uint32_t)frame_limit : 0;
    double kept = bb3_sim_get_env_number("_RAW_KEPT");
    raw_kept = kept >= 64 && kept < RAW_RING_SIZE ? (uint32_t)kept : RAW_RING_SIZE;
    if (adc_ppm != 0 || test_sine_hz != 0 || frame_limit != 0) {
        printf("%s: ADC clock error %g ppm, test sine %g Hz, frame limit %g\n", bb3_sim_instance_name, adc_ppm, test_sine_hz, frame_limit);
    }

    bb3_sim_eeprom_init(&eeprom, eeprom_data, sizeof(eeprom_data));

    uint64_t now_us = bb3_sim_time_us();
    start_us = now_us;
    last_update_us = now_us;
    set_adc_rate(CH_MON_READING_RATE_DEFAULT, now_us, 0);
    raw_write_seq = 0;
    mon_read_seq = 0;
    memset(&hw, 0, sizeof(hw));
    memset(&loop, 0, sizeof(loop));
    loop.last_us = now_us;
    loop.period_start_us = now_us;

    // the runtime and the channel, as on the board (board_init)
    return module_init();
}

static int transmit(const uint8_t *in_data, uint8_t *out_data, int data_length) {
    // out_data gets the frame built in the previous exchange, the runtime the
    // received frame
    if (!bb3_sim_receive(&sim_link.exchange, &sim_link.link, in_data, out_data, data_length)) {
        return -1;
    }

    // main loop of the firmware (board_tick)
    count_loop();
    update_model();
    module_tick();
    module_tick_us = last_update_us;
    update_model();

    // the frame for the next exchange, the rest of the frame after the
    // records is zero filled (BB3_RECORD_TAG_NONE), same as in spi.c
    bb3_sim_build(&sim_link.exchange, &sim_link.link, data_length);

    return 0;
}

uint32_t hw_mon_sync_position(float *fraction) {
    uint64_t now_us = bb3_sim_time_us();
    double position = adc_position_at(now_us);
    *fraction = (float)(position - floor(position));
    return adc_seq_at(now_us);
}

// Sync pulse: the ADC readings taken by now are before it.
static void sync_pulse(void) {
    update_model();
    bb3_sync_on_pulse();
}

////////////////////////////////////////////////////////////////////////////////
// The front mask and its LEDs, as the hardware drives them (hw/hw.c)

enum { LED_CC, LED_CV, LED_RPC, LED_RPV, LED_SENSE, LED_OE, NUM_LEDS };

static const bb3_sim_led_t leds[NUM_LEDS] = {
    [LED_CC] = { "CC", 7.8f, 26.5f, 2.9f, 1, { 0xFF2A1A } },
    [LED_CV] = { "CV", 12.85f, 26.5f, 2.9f, 1, { 0xFFD000 } },
    [LED_RPC] = { "RPC: remote programming of the current", 7.8f, 33.5f, 2.9f, 1, { 0xFF2A1A } },
    [LED_RPV] = { "RPV: remote programming of the voltage", 12.85f, 33.5f, 2.9f, 1, { 0x20E040 } },
    [LED_SENSE] = { "Remote sense", 17.95f, 33.5f, 2.9f, 1, { 0xFFD000 } },
    [LED_OE] = { "Output: green on, red coupled", 9.05f, 53.55f, 2.95f, 2, { 0x20E040, 0xFF2A1A } },
};

static void get_leds(uint8_t *states) {
    states[LED_CC] = hw.output_enabled && hw.cc;
    states[LED_CV] = hw.output_enabled && hw.cv;
    states[LED_RPC] = is_rprog_switch_on(CH_RPROG_CURRENT);
    states[LED_RPV] = is_rprog_switch_on(CH_RPROG_VOLTAGE);
    states[LED_SENSE] = hw.remote_sense;
    states[LED_OE] = !hw.output_enabled ? 0 : hw.coupled_led ? 2 : 1;
}

static const bb3_sim_front_t front = {
    .width = 2,
    .mask = front_mask_qoi,
    .mask_size = sizeof(front_mask_qoi),
    .leds = leds,
    .num_leds = NUM_LEDS,
    .get_leds = get_leds
};

static bb3_module_library_t module_library = {
    .module_type = MODULE_INFO_TYPE,
    .name = "DCP405+ Sim",
    .init = init,
    .transmit = transmit,
    .sync_pulse = sync_pulse,
    .front = &front
};

BB3_DLLEXPORT bb3_module_library_t *bb3_get_module_library() {
    return &module_library;
}
