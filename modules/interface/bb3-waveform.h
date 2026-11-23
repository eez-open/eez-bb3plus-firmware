/*
 * EEZ BB3+ Application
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

// Function generator waveforms: the modules compute the values of their
// outputs with this code (bb3-waveform.c), and BB3+ compiles the same code for
// its function generator page, so the preview there is what the module
// outputs, and the page follows the same rules.
//
// These functions keep no state of their own, so they can be called from an
// interrupt. The module changes a bb3_waveform_t (init, update) with the
// interrupt that reads it masked.

#ifndef BB3_WAVEFORM_H
#define BB3_WAVEFORM_H

#include "bb3-protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

// The parameters of a waveform. amplitude and offset can be in any unit (V, A,
// DAC codes), the value is in the same unit.
typedef struct {
    bb3_waveform_shape_t waveform;
    float frequency;   // Hz
    float phase_shift; // degrees, 0 .. 360
    float amplitude;   // peak to peak, for DC the level
    float offset;      // the middle, for the rectified ones the lowest value
    float duty;        // percent, for BB3_WAVEFORM_PULSE
} bb3_waveform_params_t;

// A waveform the module generates. The fields are private.
typedef struct {
    bb3_waveform_params_t params;
    float sample_rate;
    uint32_t start_phase; // at sample 0, from params.phase_shift
    uint32_t phase_step;  // from one sample to the next
} bb3_waveform_t;

// sample_rate: how many values per second the module takes from the waveform.
void bb3_waveform_init(bb3_waveform_t *waveform, const bb3_waveform_params_t *params, float sample_rate);

// Changed parameters. The waveform doesn't restart: the value at a sample
// depends only on the parameters and the number of the sample.
void bb3_waveform_update(bb3_waveform_t *waveform, const bb3_waveform_params_t *params);

// The value at the sample n, counted from the trigger start. n can wrap around,
// the waveform goes on without a jump. Waveforms with the same frequency stay
// their phase shift apart, also on different modules.
float bb3_waveform_get_value(const bb3_waveform_t *waveform, uint32_t n);

// The lowest and the highest value.
void bb3_waveform_get_range(const bb3_waveform_params_t *params, float *min, float *max);

// Sets the amplitude and the offset, so the waveform goes from min to max. DC
// gets the level in the middle.
void bb3_waveform_set_range(bb3_waveform_params_t *params, float min, float max);

// The waveform stays within min .. max, the limits of the output. The values
// come from a decimal text, so the check has a small tolerance: a millionth of
// the larger limit, at least 1e-6.
bool bb3_waveform_is_in_range(const bb3_waveform_params_t *params, float min, float max);

// A new shape, the waveform keeps its range. A DC level becomes the range from
// 0 to the level, and DC gets the level in the middle of the range.
void bb3_waveform_set_shape(bb3_waveform_params_t *params, bb3_waveform_shape_t waveform);

#ifdef __cplusplus
}
#endif

#endif // BB3_WAVEFORM_H
