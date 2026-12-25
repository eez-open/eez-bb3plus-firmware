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

// Function generator waveforms, see bb3-waveform.h.

#include "bb3-waveform.h"

#include <math.h>

#define BB3_PI_F 3.14159265358979f

static bool bb3_waveform_is_rectified(bb3_waveform_shape_t waveform) {
    return waveform == BB3_WAVEFORM_HALF_RECTIFIED || waveform == BB3_WAVEFORM_FULL_RECTIFIED;
}

// The phase is a 32-bit number, its whole range is one period. It wraps around
// by itself, so it stays exact however long the waveform runs.
#define BB3_PHASE_RANGE 4294967296.0f

// periods: a whole number of periods is 0
static uint32_t bb3_phase_from_periods(float periods) {
    periods -= floorf(periods);
    float phase = periods * BB3_PHASE_RANGE + 0.5f;
    // a value just below a whole number rounds up to the whole period
    return phase < BB3_PHASE_RANGE ? (uint32_t)phase : 0;
}

// -1 .. 1, the rectified ones 0 .. 2, 0 for DC
static float bb3_waveform_shape(bb3_waveform_shape_t waveform, uint32_t phase, float duty) {
    // 0 .. 1 is one period. 24 bits are exact in a float, so p stays below 1.
    float p = (float)(phase >> 8) * (1.0f / 16777216.0f);

    switch (waveform) {
    case BB3_WAVEFORM_SINE:
        return sinf(2.0f * BB3_PI_F * p);
    case BB3_WAVEFORM_HALF_RECTIFIED:
        return p < 0.5f ? 2.0f * sinf(2.0f * BB3_PI_F * p) : 0.0f;
    case BB3_WAVEFORM_FULL_RECTIFIED:
        return 2.0f * sinf(BB3_PI_F * p);
    case BB3_WAVEFORM_TRIANGLE:
        if (p < 0.25f) {
            return 4.0f * p;
        }
        if (p < 0.75f) {
            return 2.0f - 4.0f * p;
        }
        return 4.0f * p - 4.0f;
    case BB3_WAVEFORM_SQUARE:
        return p < 0.5f ? 1.0f : -1.0f;
    case BB3_WAVEFORM_PULSE:
        return 100.0f * p < duty ? 1.0f : -1.0f;
    case BB3_WAVEFORM_SAWTOOTH:
        return -1.0f + 2.0f * p;
    default:
        return 0.0f;
    }
}

void bb3_waveform_init(bb3_waveform_t *waveform, const bb3_waveform_params_t *params, float sample_rate) {
    waveform->sample_rate = sample_rate;
    bb3_waveform_update(waveform, params);
}

void bb3_waveform_update(bb3_waveform_t *waveform, const bb3_waveform_params_t *params) {
    waveform->params = *params;
    waveform->start_phase = bb3_phase_from_periods(params->phase_shift / 360.0f);
    waveform->phase_step = bb3_phase_from_periods(params->frequency / waveform->sample_rate);
}

uint32_t bb3_waveform_get_phase(const bb3_waveform_t *waveform, uint32_t n) {
    return waveform->start_phase + n * waveform->phase_step;
}

float bb3_waveform_get_value(const bb3_waveform_t *waveform, uint32_t n) {
    const bb3_waveform_params_t *params = &waveform->params;
    if (params->waveform == BB3_WAVEFORM_DC) {
        return params->amplitude;
    }
    uint32_t phase = bb3_waveform_get_phase(waveform, n);
    return params->offset + params->amplitude * bb3_waveform_shape(params->waveform, phase, params->duty) / 2.0f;
}

void bb3_waveform_get_range(const bb3_waveform_params_t *params, float *min, float *max) {
    if (params->waveform == BB3_WAVEFORM_DC) {
        *min = params->amplitude;
        *max = params->amplitude;
    } else if (bb3_waveform_is_rectified(params->waveform)) {
        *min = params->offset;
        *max = params->offset + params->amplitude;
    } else {
        *min = params->offset - params->amplitude / 2.0f;
        *max = params->offset + params->amplitude / 2.0f;
    }
}

void bb3_waveform_set_range(bb3_waveform_params_t *params, float min, float max) {
    if (params->waveform == BB3_WAVEFORM_DC) {
        params->amplitude = (min + max) / 2.0f;
        params->offset = 0;
    } else {
        params->amplitude = max - min;
        params->offset = bb3_waveform_is_rectified(params->waveform) ? min : (min + max) / 2.0f;
    }
}

bool bb3_waveform_is_in_range(const bb3_waveform_params_t *params, float min, float max) {
    float tolerance = 1e-6f * fmaxf(1.0f, fmaxf(fabsf(min), fabsf(max)));
    float low, high;
    bb3_waveform_get_range(params, &low, &high);
    return low >= min - tolerance && high <= max + tolerance;
}

void bb3_waveform_set_shape(bb3_waveform_params_t *params, bb3_waveform_shape_t waveform) {
    bb3_waveform_shape_t old_waveform = params->waveform;

    float min, max;
    bb3_waveform_get_range(params, &min, &max);
    params->waveform = waveform;

    // the same parameters between two rectified or two other shapes
    if (waveform == old_waveform || (
        old_waveform != BB3_WAVEFORM_DC && waveform != BB3_WAVEFORM_DC &&
        bb3_waveform_is_rectified(old_waveform) == bb3_waveform_is_rectified(waveform)
    )) {
        return;
    }

    if (old_waveform == BB3_WAVEFORM_DC) {
        // the range from 0 to the level
        if (max > 0) {
            min = 0;
        } else {
            max = 0;
        }
    }

    bb3_waveform_set_range(params, min, max);
}
