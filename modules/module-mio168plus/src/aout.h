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

#ifndef AOUT_H
#define AOUT_H

////////////////////////////////////////////////////////////////////////////////
// aout.c - analog outputs: AOUT1, AOUT2 (DAC7760, voltage or current) and
// AOUT3, AOUT4 (DAC7563, voltage only, always enabled)

#include "module.h"

#define AOUT_NUM_CHANNELS 4
#define AOUT_NUM_DAC7760_CHANNELS 2

// source mode, same values as the SourceMode enum in the SCPI section of the
// project
#define AOUT_MODE_CURRENT 0
#define AOUT_MODE_VOLTAGE 1

// DAC7760 ranges: voltage 0 - 0..5 V, 1 - 0..10 V, 2 - +-5 V, 3 - +-10 V;
// current 0 - 4..20 mA, 1 - 0..20 mA, 2 - 0..24 mA
#define AOUT_NUM_VOLTAGE_RANGES 4
#define AOUT_NUM_CURRENT_RANGES 3

// DAC7563 output range
#define AOUT_DAC7563_MIN -10.0f
#define AOUT_DAC7563_MAX 10.0f

// Initializes the DACs: AOUT1, AOUT2 output off, voltage mode, 0..5 V and
// 4..20 mA ranges, all voltages 0 V, currents 4 mA. Returns false on SPI
// error.
bool aout_init(void);
// *RST: the settings of aout_init, written to the DACs (not reset). The
// function generator must not drive the outputs.
bool aout_reset(void);
// After IO_RESET (board_io_reset), the DACs are at their power-on state: the
// settings are written to them again, the ranges of the function generator
// too. Returns false on SPI error.
bool aout_restore(void);

// AOUT1, AOUT2
static inline bool aout_is_dac7760(uint8_t channel) {
    return channel < AOUT_NUM_DAC7760_CHANNELS;
}

// The following functions don't check the arguments (channel, range, value
// within the range limits), only the result of writing to the DAC is
// returned. Values are clamped to the new limits when the range changes.

uint8_t aout_get_mode(uint8_t channel);
bool aout_set_mode(uint8_t channel, uint8_t mode); // DAC7760 only

uint8_t aout_get_voltage_range(uint8_t channel);
bool aout_set_voltage_range(uint8_t channel, uint8_t range); // DAC7760 only
uint8_t aout_get_current_range(uint8_t channel);
bool aout_set_current_range(uint8_t channel, uint8_t range); // DAC7760 only

// of the ranges of AOUT1 and AOUT2
void aout_get_voltage_range_limits(uint8_t range, float *min, float *max);
void aout_get_current_range_limits(uint8_t range, float *min, float *max);
// of the range in use
void aout_get_voltage_limits(uint8_t channel, float *min, float *max);
void aout_get_current_limits(uint8_t channel, float *min, float *max); // DAC7760 only

float aout_get_voltage(uint8_t channel);
bool aout_set_voltage(uint8_t channel, float voltage);
float aout_get_current(uint8_t channel);
bool aout_set_current(uint8_t channel, float current); // DAC7760 only

// AOUT3, AOUT4 are always enabled
bool aout_is_output_enabled(uint8_t channel);
bool aout_set_output_enabled(uint8_t channel, bool enabled); // DAC7760 only

// Function generator. begin: the output is driven by funcgen_write (the
// fixed settings are kept, but not written to the DAC until end), DAC7760 is
// enabled in the smallest range of the source mode that covers min .. max.
// It can be called again while running (new waveform parameters), the DAC is
// written only if the range changes. write is called from the sample timer
// interrupt. end: the fixed settings are written again.
bool aout_funcgen_begin(uint8_t channel, float min, float max);
void aout_funcgen_write(uint8_t channel, float value);
bool aout_funcgen_end(uint8_t channel);

// BB3+ inhibit: while inhibited, AOUT1, AOUT2 are disabled and AOUT3, AOUT4
// are at 0 V, also with the function generator. The settings are kept and
// written again when the inhibit is released.
void aout_set_inhibited(bool inhibited);

#endif // AOUT_H
