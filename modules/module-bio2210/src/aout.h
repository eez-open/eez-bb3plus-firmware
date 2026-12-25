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

#ifndef AOUT_H
#define AOUT_H

////////////////////////////////////////////////////////////////////////////////
// aout.c - the analog outputs AOUT1 and AOUT2 (DAC1 and DAC2 on the front
// panel), 0 .. 10 V. DAC1 of the MCU with an op-amp, 2.5 mV per step. The lowest
// output voltage is a few mV.

#include "module.h"

#define AOUT_MIN 0.0f
#define AOUT_MAX 10.0f

// both 0 V
void aout_init(void);

// AOUT_MIN .. AOUT_MAX. With the function generator running on the output the
// voltage is kept for when it stops.
void aout_set_voltage(uint8_t aout, float voltage);
float aout_get_voltage(uint8_t aout);

// writes the output again, with the changed calibration
void aout_update(uint8_t aout);

// The function generator (funcgen.c) drives these outputs (bit 0 - AOUT1), from the time
// origin (hw_dac_run). The others have their voltage.
void aout_run_funcgen(uint8_t aouts, uint64_t origin);
// The code of the DAC for the voltage, with the calibration, 0 .. HW_DAC_CODE_MAX, not
// rounded
float aout_get_code(uint8_t aout, float voltage);

// BB3+ inhibit: 0 V while inhibited, also with the function generator running
void aout_set_inhibited(bool inhibited);

#endif // AOUT_H
