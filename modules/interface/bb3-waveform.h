/*
 * EEZ BB3+ module interface
 *
 * MIT License
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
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

// The phase at the sample n, the whole range of its 32 bits is one period. For a module
// that makes the waveform in another way, e.g. with a timer or from a table, in step
// with the values of bb3_waveform_get_value.
uint32_t bb3_waveform_get_phase(const bb3_waveform_t *waveform, uint32_t n);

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
