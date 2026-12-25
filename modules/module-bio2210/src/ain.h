/*
 * EEZ DIB BIO2210 firmware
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
// ain.c - the analog inputs AIN1 .. AIN8, positive voltages: AIN1 and AIN2 up to
// 100 V, AIN3 .. AIN8 up to 10 V. There is one range for each. The value is the
// average of the readings (readings.c) over the last NPLC line periods.
//
// Each input can be turned off. The inputs share one ADC (hw.h), so the fewer are
// on, the more readings per second each has. A signal faster than half of them looks
// like a slower one.
//
// With the Fast ADC of an input only that input is read, much more often: the other
// ones that are on have no values, and the digital inputs no samples.

#include "module.h"

#define AIN_ALL ((1 << NUM_AIN) - 1)

// AIN1 and AIN2
#define AIN_NUM_100V 2

// the longest average, line periods
#define AIN_NPLC_MAX 25.0f
#define AIN_NPLC_DEFAULT 1.0f

#define AIN_LINE_FREQUENCY_DEFAULT 50

// Fast ADC of an input
typedef enum {
    AIN_FAST_OFF,
    AIN_FAST_250K, // 250000 readings per second
    AIN_FAST_500K, // 500000

    AIN_NUM_FAST
} ain_fast_t;

void ain_init(void);
// The ADC starts.
void ain_start(void);
// *RST: all the inputs on, no Fast ADC, the default NPLC
void ain_reset(void);
// From the main loop: the averages with the new readings.
void ain_tick(void);

// The inputs that are on, bit 0 - AIN1. One that is off has no value, and its stream
// no samples. Without its input the Fast ADC goes off.
void ain_set_enabled(uint8_t inputs);
uint8_t ain_get_enabled(void);
// Only one input has the Fast ADC: the one before it goes to AIN_FAST_OFF. The input
// also goes on. The other inputs that are on are read again after AIN_FAST_OFF.
void ain_set_fast(uint8_t ain, ain_fast_t fast);
ain_fast_t ain_get_fast(uint8_t ain);
// The inputs that are read: the ones that are on, or the one with the Fast ADC.
uint8_t ain_get_active(void);
// Of each input that is read. The digital inputs are read as often, also with all the
// analog inputs off, but not with the Fast ADC.
double ain_get_readings_per_second(void);

// V, NAN before the first reading and while the input is not read
float ain_get_value(uint8_t ain);
// the input voltage of the ADC full scale, V: a bit over 100 or 10 V
float ain_get_full_scale(uint8_t ain);
// the last readings are at the end of the range of the ADC
bool ain_is_overflow(uint8_t ain);

// 0 (one reading, or 80 us of them) .. AIN_NPLC_MAX
void ain_set_nplc(uint8_t ain, float nplc);
float ain_get_nplc(uint8_t ain);

// 50 or 60 Hz, false for another value
bool ain_set_line_frequency(int32_t frequency);
int32_t ain_get_line_frequency(void);

// the calibration of the input changed
void ain_update(uint8_t ain);

#endif // AIN_H
