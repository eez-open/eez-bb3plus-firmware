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

#ifndef HW_H
#define HW_H

// The boundary to the hardware: the code of src/ reaches the hardware only
// through these functions. src/hw/ implements them on the board and
// src/simulator/hw_sim.c in the simulator, except the DAC outputs, which
// dac_output.c implements for both: the DAC tick of each writes what
// dac_compute_values() gives (dac_output.h).

#include <stdbool.h>
#include <stdint.h>

#include "module.h"

////////////////////////////////////////////////////////////////////////////////
// Time

// milliseconds, wraps around
uint32_t hw_tick_ms(void);
// microseconds, wraps around, called at least every few seconds
uint32_t hw_tick_us(void);

////////////////////////////////////////////////////////////////////////////////
// What the DACs output, implemented in dac_output.c and executed by the DAC
// tick. The values are DAC codes, resource is CH_RESOURCE_U or CH_RESOURCE_I.

// a fixed value (16-bit)
void hw_set_u_dac(uint16_t value);
void hw_set_i_dac(uint16_t value);
// ramp from 0 to the value after the delay (s)
void hw_set_dac_ramp(uint8_t resource, float delay, float duration, uint16_t value);
// the waveforms start: the DAC ticks are counted from here
void hw_start_dac_waveforms(void);
// a waveform, amplitude and offset in DAC codes. The waveform doesn't restart,
// its value comes from the DAC ticks since hw_start_dac_waveforms().
void hw_set_dac_waveform(uint8_t resource, const bb3_waveform_params_t *params);
// the value of a waveform with these parameters (e.g. in V) at the current DAC
// tick, false if the DAC doesn't output a waveform now (e.g. inhibited)
bool hw_get_dac_waveform_value(uint8_t resource, const bb3_waveform_params_t *params, float *value);
// the next DAC tick, counted from hw_start_dac_waveforms()
uint32_t hw_get_dac_waveform_tick(void);
// the code the waveform has in a DAC tick, also in a later one, false if the DAC
// doesn't output a waveform now
bool hw_get_dac_waveform_code(uint8_t resource, uint32_t tick, uint16_t *code);

////////////////////////////////////////////////////////////////////////////////
// The DAC tick (src/hw/dac.c, src/simulator/hw_sim.c)

// the U code the DAC tick wrote last, i.e. what the DAC outputs now
uint16_t hw_get_u_dac(void);
// the I DAC outputs what it is set to now, not at the next DAC tick
void hw_write_i_dac_now(void);
// The DAC tick doesn't run between these two, so it doesn't read a half-written
// state of dac_output.c (src/hw/dac.c masks its timer interrupt, the simulator
// runs it in the thread that sets the state)
void hw_lock_dac_tick(void);
void hw_unlock_dac_tick(void);

////////////////////////////////////////////////////////////////////////////////
// Outputs and switches

void hw_set_output_enable(bool enable);
// the down programmer (SET_DP), channel.c decides when it is on
void hw_set_dp_enable(bool enable);
// the output LED is red instead of green while the module is coupled
void hw_set_coupled_led(bool coupled);

// ~DIB_FAULT, the line shared by all the slots: pulled low by this module
// (released with false), and a falling edge seen since the last call
void hw_set_dib_fault(bool pull_low);
bool hw_take_dib_fault_edge(void);
// the switch of the current range on (CURR_HI or CURR_LO), the other one off;
// both off while the output is off (the output is disconnected)
void hw_set_current_range(uint8_t range);
void hw_set_current_range_off(void);
void hw_set_ovp_enable(bool enable);
void hw_set_remote_sense(bool enable);
// the switch of the programmed value on (CH_RPROG_...), the other one off
void hw_set_remote_programming(uint8_t rprog);

////////////////////////////////////////////////////////////////////////////////
// Inputs

// IOEXP inputs
bool hw_is_cc_active(void);
bool hw_is_cv_active(void);
bool hw_is_power_good(void);
bool hw_is_rsense_error(void);
// the HW OVP comparator fired since the last call (also a short pulse, which
// clears the output enable in the hardware)
bool hw_take_ovp_fault(void);

// the module test passed: the ADC answered at the last power-up of the
// isolated side (true before it, without power the channel has a power fault;
// true in the simulator)
bool hw_is_test_ok(void);

////////////////////////////////////////////////////////////////////////////////
// ADC: U_mon and I_mon

// Average of the ADC readings taken since the last call, as a fraction of the
// full scale (-1 .. 1), returns false if there are no new readings.
bool hw_read_mon(float *u_mon, float *i_mon);

// ADC readings per second of hw_read_mon (one of the channel_mon_rate values):
// CH_MON_READING_RATE_DEFAULT from the start, the field sample streams switch
// to faster ones when they need them (streams.c).
#define CH_MON_READING_RATE_DEFAULT 1000U
uint32_t hw_mon_reading_rate(void);

// The begin and the end of a switch of the ADC rate. begin true: the capture
// is stopped, *reading is the number of the readings taken at the old rate,
// the readings from it on are at the new rate (the readings at the change are
// invalid, hw_get_mon_reading), call end after the runtime knows
// (bb3_streams_change_rate). begin false: no switch, the capture runs, end is
// not called.
bool hw_mon_rate_switch_begin(uint32_t rate, uint32_t *reading);
void hw_mon_rate_switch_end(void);

// Raw ADC readings of U_mon and I_mon, signed, of CH_MON_RAW_BITS bits at
// every rate (CH_MON_RAW_MAX is the full scale), numbered from 0 (wraps
// around), for the field sample streams (streams.c): the number of readings
// taken so far, the oldest reading still kept, the position of the sync pulse
// (the reading in progress and the part of it done, from the sync interrupt)
// and one reading, false if it is not taken yet or not kept any more.
#define CH_MON_RAW_BITS 24
#define CH_MON_RAW_MAX ((1 << (CH_MON_RAW_BITS - 1)) - 1)
uint32_t hw_mon_readings_taken(void);
uint32_t hw_mon_oldest_reading(void);
uint32_t hw_mon_sync_position(float *fraction);
bool hw_get_mon_reading(uint32_t reading, int32_t *u_raw, int32_t *i_raw);

////////////////////////////////////////////////////////////////////////////////
// Other

// Channel temperature in C, returns false if it can't be read.
bool hw_read_temperature(float *temperature);

// The unique device ID of the MCU (96 bits), for the serial number
void hw_get_unique_id(uint32_t id[3]);

// The lines of the hardware for DIAGnostic:INFOrmation:ADC? (the ADC capture,
// after the set and measured values), CPU? (the CPU load and the loop
// counters) and REGS? (the chips on SPI3: the temperature sensor, the IOEXP)
void hw_diag_adc_lines(diag_line_t line, void *ctx);
void hw_diag_cpu_lines(diag_line_t line, void *ctx);
void hw_diag_regs_lines(diag_line_t line, void *ctx);

// EEPROM (M24C32, 4 KB), return false on error
#define HW_EEPROM_SIZE 4096
bool hw_eeprom_read(uint16_t address, void *data, uint16_t size);
bool hw_eeprom_write(uint16_t address, const void *data, uint16_t size);

#endif // HW_H
