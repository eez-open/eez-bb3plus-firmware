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

#ifndef FUNCGEN_H
#define FUNCGEN_H

////////////////////////////////////////////////////////////////////////////////
// funcgen.c - function generator: waveforms on the digital outputs (DOUT1 ..
// DOUT8) and the analog outputs (AOUT1 .. AOUT4), as in BB3 MIO168.
//
// Each output has a trigger mode, FIXed or FUNCgen. Outputs in FUNCgen mode
// run their waveform from the trigger start (INITiate, *TRG) and return to
// their fixed values on ABORt, see "Trigger" in docs/module_protocol.md. The
// runtime keeps the trigger state (bb3_trigger_..., bb3-module.h) and runs
// the trigger commands, funcgen.c gives it the callbacks.

#include "module.h"
#include "aout.h"

// samples per second, each sample updates the digital outputs and one of the
// running analog outputs (round robin)
#define FUNCGEN_SAMPLE_RATE 30000

#define FUNCGEN_NUM_DOUT 8

// funcgen resources: DOUT1 .. DOUT8 pins, then AOUT1 .. AOUT4
#define FUNCGEN_RESOURCE_DOUT1 0
#define FUNCGEN_RESOURCE_AOUT1 FUNCGEN_NUM_DOUT
#define FUNCGEN_NUM_RESOURCES (FUNCGEN_NUM_DOUT + AOUT_NUM_CHANNELS)

// The waveform parameters of a resource are a bb3_waveform_params_t. Digital
// outputs: DC, SQUARE and PULSE only, high if the value is above 0.5.
//
// The functions that return int return 0 or the SCPI error
// (BB3_SCPI_ERROR_...).

// also the trigger callbacks (bb3_trigger_init)
void funcgen_init(void);
// *RST: the waveforms stop (bb3_trigger_abort), the trigger modes FIXed, the
// default parameters
void funcgen_reset(void);

// true if the waveform of the resource is running
bool funcgen_is_running(uint8_t resource);

// Trigger mode of the resource. Can't be changed while the trigger is
// INITIATED or EXECUTING (bb3_trigger_is_locked).
bb3_trigger_mode_t funcgen_get_trigger_mode(uint8_t resource);
bb3_scpi_error_t funcgen_set_trigger_mode(uint8_t resource, bb3_trigger_mode_t mode);

// Waveform parameters. The setters check the values (BB3 limits and errors),
// return 0 or the SCPI error. A running waveform is updated immediately.
const bb3_waveform_params_t *funcgen_get_params(uint8_t resource);
bb3_scpi_error_t funcgen_set_waveform(uint8_t resource, bb3_waveform_shape_t waveform);
bb3_scpi_error_t funcgen_set_frequency(uint8_t resource, double frequency);
bb3_scpi_error_t funcgen_set_phase_shift(uint8_t resource, double phase_shift);
bb3_scpi_error_t funcgen_set_amplitude(uint8_t resource, double amplitude);
bb3_scpi_error_t funcgen_set_offset(uint8_t resource, double offset);
bb3_scpi_error_t funcgen_set_duty(uint8_t resource, double duty);

// MIN, MAX and DEF of a parameter (FUNCGEN_PARAMETER_...), for the SCPI
// commands; the amplitude and the offset are within the limits of the
// resource in its current mode
#define FUNCGEN_PARAMETER_FREQUENCY 0
#define FUNCGEN_PARAMETER_PHASE_SHIFT 1
#define FUNCGEN_PARAMETER_AMPLITUDE 2
#define FUNCGEN_PARAMETER_OFFSET 3
#define FUNCGEN_PARAMETER_DUTY 4
void funcgen_get_limits(uint8_t resource, uint8_t parameter, float *min, float *max, float *def);

// The source mode (AOUT_MODE_...) of an analog output: the waveform of the
// function generator is for the mode, so it can't be changed while the
// waveform runs (BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER). A new mode
// (AOUT1, AOUT2) sets the waveform parameters to the defaults of the mode.
// Return 0 or the SCPI error: check only checks.
bb3_scpi_error_t funcgen_check_aout_mode(uint8_t aout, uint8_t mode);
bb3_scpi_error_t funcgen_set_aout_mode(uint8_t aout, uint8_t mode);

// Value (V, A or 0/1) the function generator outputs now, false if the
// resource is not running.
bool funcgen_get_value(uint8_t resource, float *value);

// Digital outputs driven by the function generator (bit 0 - DOUT1).
uint8_t funcgen_get_dout_mask(void);

// The digital outputs (bit 0 - DOUT1). funcgen.c owns their state: the sample
// interrupt writes the outputs (hw_dout_write) with the pins it drives and the
// fixed state of the others.
//
// The fixed state, of the pins not driven by the function generator. Returns
// false on SPI error.
bool dout_set_fixed_state(uint8_t state);
uint8_t dout_get_fixed_state(void);
// The fixed state with the pins driven by the function generator.
uint8_t dout_get_output_state(void);
// BB3+ inhibit: all the digital outputs low while inhibited, also the ones the
// function generator drives. The state is kept.
void dout_set_inhibited(bool inhibited);

// Called by the sample timer interrupt (or by the simulator), computes and
// writes the next sample.
void funcgen_on_sample(void);

#endif // FUNCGEN_H
