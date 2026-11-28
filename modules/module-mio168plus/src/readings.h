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

#ifndef READINGS_H
#define READINGS_H

////////////////////////////////////////////////////////////////////////////////
// readings.c - the ADC readings and the DIN state of each window, the time
// base of the field sample streams (streams.c)

#include "module.h"
#include "afe3/ain.h"

void readings_init(void);
// The ADC (re)starts converting: the measurement of the real reading rate
// starts again.
void readings_on_adc_start(void);
// ADC interrupt: the reading seq (all four channels), valid false if it
// couldn't be read
void readings_set(uint32_t seq, const int32_t raw[AIN_NUM_CHANNELS], bool valid);
// ADC interrupt: the readings below seq are final from now on
void readings_publish(uint32_t seq);
// The nominal readings per second, the readings in a window (1 ms, a power of
// two) and the measured readings per second (the last measured error of the
// ADC clock if not measured at this rate yet)
uint32_t readings_get_nominal_rate(void);
uint32_t readings_get_window_readings(void);
double readings_get_measured_rate(void);
// ADC interrupt: the reading seq is the last one of its window, the number of
// the window of the reading seq (readings_set_din)
bool readings_is_window_end(uint32_t seq);
uint32_t readings_get_window(uint32_t seq);
// DIN state at the end of the window
void readings_set_din(uint32_t window, uint8_t din);
// The readings from seq on are at the rate (hw_adc_rate_switch_begin): the
// windows before seq are processed now (the last one can be shorter), the
// windows at the new rate start at seq.
void readings_on_rate_change(uint32_t rate, uint32_t seq);
// final readings so far and the oldest still kept
uint32_t readings_taken(void);
uint32_t readings_oldest(void);
// first reading not processed yet by readings_tick()
uint32_t readings_get_processed_seq(void);
// false if the reading is not kept anymore or not valid
bool readings_get(uint8_t channel, uint32_t seq, int32_t *raw);
// A range switch of the AIN channel begins (ain.c): its readings from seq on
// are not valid, the ones taken already and the new ones.
void readings_invalidate_begin(uint8_t channel, uint32_t seq);
// The range switch ends: the next count readings of the channel are not valid
// either (the range settles).
void readings_invalidate_end(uint8_t channel, uint32_t count);
// the last DIN state read
uint8_t readings_get_din(void);
// The DIN state at the reading seq: read at the end of its window if seq is
// the last reading of it, else of the window before, or the newest older one
// if the DIN was not read then. false if there is none.
bool readings_get_din_at(uint32_t seq, uint8_t *din);
// Main loop: the complete windows to the AIN samples (ain_on_samples) and the
// field sample streams, the measurement of the real reading rate.
void readings_tick(void);

#endif // READINGS_H
