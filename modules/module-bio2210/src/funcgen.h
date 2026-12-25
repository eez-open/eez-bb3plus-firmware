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

#ifndef FUNCGEN_H
#define FUNCGEN_H

////////////////////////////////////////////////////////////////////////////////
// funcgen.c - function generator: waveforms on the digital outputs (DOUT1 ..
// DOUT7), the analog outputs (AOUT1, AOUT2) and the switches (SW1 .. SW7).
//
// Each output has a trigger mode, FIXed or FUNCgen. Outputs in FUNCgen mode
// run their waveform from the trigger start (INITiate, *TRG) and return to
// their fixed values on ABORt, see "Trigger" in docs/module_protocol.md. The
// runtime keeps the trigger state (bb3_trigger_..., bb3-module.h) and runs
// the trigger commands, funcgen.c gives it the callbacks.

#include "module.h"

// samples per second, for the slow waveforms of the digital outputs and the switches
#define FUNCGEN_SAMPLE_RATE 50000

// funcgen resources: DOUT1 .. DOUT7 pins, then AOUT1, AOUT2, then the switches SW1 .. SW7
#define FUNCGEN_RESOURCE_DOUT1 0
#define FUNCGEN_RESOURCE_AOUT1 NUM_DOUT
#define FUNCGEN_RESOURCE_SWITCH1 (NUM_DOUT + NUM_AOUT)
#define FUNCGEN_NUM_RESOURCES (NUM_DOUT + NUM_AOUT + NUM_SWITCHES)

// The waveform parameters of a resource are a bb3_waveform_params_t. Digital
// outputs and switches: DC, SQUARE and PULSE only, high (on) if the value is above 0.5.
//
// The functions that return int return 0 or the SCPI error
// (BB3_SCPI_ERROR_...).

// also the trigger callbacks (bb3_trigger_init)
void funcgen_init(void);
// From the main loop: the switches (ioexp_set_funcgen), before ioexp_tick.
void funcgen_tick(void);
// *RST: the waveforms stop (bb3_trigger_abort), the trigger modes FIXed, the
// default parameters
void funcgen_reset(void);

// true if the waveform of the resource is running
bool funcgen_is_running(uint8_t resource);

// Trigger mode of the resource. Can't be changed while the trigger is
// INITIATED or EXECUTING (bb3_trigger_is_locked). A digital output in the FUNCgen
// mode takes its pin (pins.h): BB3_SCPI_ERROR_SETTINGS_CONFLICT if it is in use.
bb3_trigger_mode_t funcgen_get_trigger_mode(uint8_t resource);
bb3_scpi_error_t funcgen_set_trigger_mode(uint8_t resource, bb3_trigger_mode_t mode);

// Waveform parameters. The setters check the values, return 0 or the SCPI error. A running waveform is updated immediately.
const bb3_waveform_params_t *funcgen_get_params(uint8_t resource);
bb3_scpi_error_t funcgen_set_waveform(uint8_t resource, bb3_waveform_shape_t waveform);
bb3_scpi_error_t funcgen_set_frequency(uint8_t resource, double frequency);
bb3_scpi_error_t funcgen_set_phase_shift(uint8_t resource, double phase_shift);
bb3_scpi_error_t funcgen_set_amplitude(uint8_t resource, double amplitude);
bb3_scpi_error_t funcgen_set_offset(uint8_t resource, double offset);
bb3_scpi_error_t funcgen_set_duty(uint8_t resource, double duty);

// MIN, MAX and DEF of a parameter (FUNCGEN_PARAMETER_...), for the SCPI
// commands; the amplitude and the offset are within the limits of the
// output
#define FUNCGEN_PARAMETER_FREQUENCY 0
#define FUNCGEN_PARAMETER_PHASE_SHIFT 1
#define FUNCGEN_PARAMETER_AMPLITUDE 2
#define FUNCGEN_PARAMETER_OFFSET 3
#define FUNCGEN_PARAMETER_DUTY 4
void funcgen_get_limits(uint8_t resource, uint8_t parameter, float *min, float *max, float *def);

// Value (V or 0/1) the function generator outputs now, false if the
// resource is not running.
bool funcgen_get_value(uint8_t resource, float *value);

// Digital outputs driven by the function generator (bit 0 - DOUT1).
uint8_t funcgen_get_dout_mask(void);

// The calibration of the analog output changed.
void funcgen_update_aout(uint8_t aout);

// The digital outputs (bit 0 - DOUT1). funcgen.c owns their state: the sample
// interrupt writes the outputs (hw_dout_write) with the pins it drives and the
// fixed state of the others.
//
// The fixed state, of the pins not driven by the function generator.
void dout_set_fixed_state(uint8_t state);
uint8_t dout_get_fixed_state(void);
// The fixed state with the pins driven by the function generator.
uint8_t dout_get_output_state(void);
// The pins the module itself drives, instead of their fixed state: the chip select
// of the SPI (serial.c).
void dout_set_driven_pins(uint8_t mask, uint8_t state);
// BB3+ inhibit: all the digital outputs low while inhibited, also the ones the
// function generator drives. The state is kept.
void dout_set_inhibited(bool inhibited);

// Called by the sample timer interrupt (or by the simulator), computes and
// writes the next sample of the digital outputs.
void funcgen_on_sample(void);
// The codes of the DAC, from the code number first, HW_DAC_RATE per second. Called by the
// interrupt of the DAC (or by the simulator).
void funcgen_get_codes(uint8_t aout, uint64_t first, uint16_t *codes, uint32_t count);

#endif // FUNCGEN_H
