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

#ifndef DAC_OUTPUT_H
#define DAC_OUTPUT_H

////////////////////////////////////////////////////////////////////////////////
// dac_output.c - what the DACs output (FIXED / RAMP / WAVEFORM), for the DAC
// tick of the board (src/hw/dac.c) and of the simulator

#include "module.h"

// Period of dac_tick(), the ramps and waveforms are computed in these steps.
#define DAC_TICK_PERIOD_SEC (200.0e-6f)

// The DAC values the outputs should have in this tick, then the ramps and the
// waveforms advance by one tick. What the DACs output is set with the hw_...
// functions in hw.h.
void dac_compute_values(uint16_t *u_dac, uint16_t *i_dac);
// The DAC value of the resource (CH_RESOURCE_...) in this tick, nothing
// advances
uint16_t dac_get_value(uint8_t resource);

#endif // DAC_OUTPUT_H
