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
// average of the readings (streams.c) over the last NPLC line periods.

#include "module.h"

// AIN1 and AIN2
#define AIN_NUM_100V 2

// the longest average, line periods
#define AIN_NPLC_MAX 25.0f
#define AIN_NPLC_DEFAULT 1.0f

#define AIN_LINE_FREQUENCY_DEFAULT 50

void ain_init(void);
// *RST: the default NPLC
void ain_reset(void);
// From the main loop: the averages with the new readings.
void ain_tick(void);

// V, NAN before the first reading
float ain_get_value(uint8_t ain);
// the input voltage of the ADC full scale, V: a bit over 100 or 10 V
float ain_get_full_scale(uint8_t ain);
// the last reading is at the end of the range of the ADC
bool ain_is_overflow(uint8_t ain);

// 0 (one reading) .. AIN_NPLC_MAX
void ain_set_nplc(uint8_t ain, float nplc);
float ain_get_nplc(uint8_t ain);

// 50 or 60 Hz, false for another value
bool ain_set_line_frequency(int32_t frequency);
int32_t ain_get_line_frequency(void);

// the calibration of the input changed
void ain_update(uint8_t ain);

#endif // AIN_H
