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

#ifndef AIN_H
#define AIN_H

////////////////////////////////////////////////////////////////////////////////
// afe3/ain.c - analog inputs AIN1 .. AIN4 (AFE3+ ranges, ADC gains,
// averaging, auto range)

#include "../module.h"

#define AIN_NUM_CHANNELS 4

// the number of ranges of AIN1 .. AIN4 (the table in afe3/ain.c). The
// calibrations (cal.c) are stored by the ranges, a change moves the EEPROM
// records.
#define AIN1_NUM_RANGES 2
#define AIN2_NUM_RANGES 2
#define AIN3_NUM_RANGES 3
#define AIN4_NUM_RANGES 3
#define AIN_MAX_NUM_RANGES 3
#define AIN_NUM_RANGES_TOTAL (AIN1_NUM_RANGES + AIN2_NUM_RANGES + AIN3_NUM_RANGES + AIN4_NUM_RANGES)

// ain_set_range: range selected automatically
#define AIN_RANGE_AUTO 0xFE
// ain_get_range: range not set yet, the AFE is missing, or the last range
// switch failed (the range field or ain_set_range sets it again)
#define AIN_RANGE_NOT_SET 0xFF

// AFE ID read from IOEXP1 AFE_ID1, AFE_ID0
#define AFE_ID_AFE3PLUS 0b01
#define AFE_ID_UNKNOWN 0xFF

// AIN samples per second (AIN values, NPLC, auto range, AC analysis): each is
// the average of a window of ADC readings (readings_get_window_readings())
#define AIN_SAMPLE_RATE 1000
// ADC readings per second, nominal (the ADC clock is its internal
// oscillator, readings.c measures the real rate): AIN_READINGS_PER_SECOND
// (16 kSPS, 24-bit, ~17 effective bits) normally,
// AIN_MID_READINGS_PER_SECOND or AIN_MAX_READINGS_PER_SECOND (16-bit, ~15 and
// ~12 effective bits) while a field sample stream needs a faster one
// (streams.c)
#define AIN_READINGS_PER_SECOND 16000
#define AIN_MID_READINGS_PER_SECOND 32000
#define AIN_MAX_READINGS_PER_SECOND 64000

// Values are moving averages of the last N AIN samples (1 - no averaging).
// The window is set directly or as NPLC (number of power line cycles, 0 ..
// AIN_NPLC_MAX, N = NPLC * AIN_SAMPLE_RATE / line frequency).
#define AIN_AVERAGE_MAX_SIZE 512
#define AIN_AVERAGE_DEFAULT_SIZE 16
#define AIN_NPLC_MAX 25.0f

// Reads the AFE ID, if it is AFE3+ sets all the AFE outputs off and the
// default ranges (auto). Returns false if the AFE is missing or doesn't
// respond.
bool ain_init(void);
uint8_t ain_get_afe_id(void);
// true if AFE3+ was detected, analog inputs are not available otherwise
bool ain_is_afe_present(void);
// Sets the AFE outputs and ADC gains of the selected ranges again, after IO
// reset.
bool ain_restore(void);

// Called by readings.c with each AIN sample (AIN_SAMPLE_RATE): the average of
// the ADC readings of the window, valid false if the channel has no valid
// reading in it.
void ain_on_samples(const int32_t raw[AIN_NUM_CHANNELS], const bool valid[AIN_NUM_CHANNELS]);

// Raw ADC reading of the channel to the calibrated value, for the field sample
// streams: value = offset + scale * raw for the reading seq (the range in
// effect at it), the same up to *end_seq (the next range change) if *has_end.
// Returns false if the range is not set.
bool ain_get_transform(uint8_t channel, uint32_t seq, float *offset, float *scale, uint32_t *end_seq, bool *has_end);

// Main loop, after the samples: a channel that gets no valid samples has no
// value.
void ain_tick(void);

// Measured value of the channel (V or A), NAN if the range is not set or there
// is no measurement now (e.g. the ADC doesn't convert).
float ain_get_value(uint8_t channel);

// Sets the range of the channel (0 .. ain_get_num_ranges() - 1, see the
// table in afe3/ain.c) or AIN_RANGE_AUTO. Returns false if the channel or
// range is invalid or the AFE outputs couldn't be set.
bool ain_set_range(uint8_t channel, uint8_t range);
// The range as the fields and the SCPI commands set it: 0 - auto range, 1 ..
// ain_get_num_ranges() - the range + 1. It reads as 0 also while the range is
// not set. ain_set_range_setting returns false if the setting is invalid
// (ain_is_range_setting) or the AFE outputs couldn't be set.
bool ain_is_range_setting(uint8_t channel, int32_t setting);
uint8_t ain_get_range_setting(uint8_t channel);
bool ain_set_range_setting(uint8_t channel, int32_t setting);
// Range in use (also when auto range is on), AIN_RANGE_NOT_SET if not set.
uint8_t ain_get_range(uint8_t channel);
bool ain_is_auto_range(uint8_t channel);
// Returns the number of ranges of the channel, 0 if the channel is invalid.
uint8_t ain_get_num_ranges(uint8_t channel);
// the channel measures current (AIN2, AIN4), else voltage (AIN1, AIN3)
bool ain_is_current(uint8_t channel);
// The nominal range (V or A), e.g. 50 for +-50 V, NAN if invalid.
float ain_get_nominal_range(uint8_t channel, uint8_t range);
// Measured full scale (V or A) of the range, ADC full scale / PGA gain.
float ain_get_full_scale(uint8_t channel, uint8_t range);

// Sets the moving average window size (1 .. AIN_AVERAGE_MAX_SIZE), returns
// false if invalid. The average is restarted.
bool ain_set_average_size(uint8_t channel, uint32_t size);
uint32_t ain_get_average_size(uint8_t channel);
// Sets the window size as NPLC (0 .. AIN_NPLC_MAX), returns false if
// invalid.
bool ain_set_nplc(uint8_t channel, float nplc);
float ain_get_nplc(uint8_t channel);
// Line frequency (50 or 60 Hz) used for NPLC, the window sizes are set again
// so the NPLC of each channel stays the same. Returns false if it is not 50
// or 60.
bool ain_set_line_frequency(uint32_t frequency);
uint32_t ain_get_line_frequency(void);

#endif // AIN_H
