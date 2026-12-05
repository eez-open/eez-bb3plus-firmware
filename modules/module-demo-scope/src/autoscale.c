/*
 * EEZ BB3+ Demo Scope module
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

#include <math.h>

#include "module.h"
#include "hw.h"

////////////////////////////////////////////////////////////////////////////////
// AUTOSCALE: the scope finds the signals and sets itself up for them, from
// captures it takes with the settings it tries:
//
//   1. vertical  every channel on, peak detect at 5 ms/div (so a fast signal
//                shows its whole envelope): the smallest volts per division
//                of the 1-2-5 sequence that fits the signal (and its noise)
//                in 7 of the 8 divisions, the offset that centers it, again
//                until they stay the same. A channel with less than 10 mV at the
//                input connector has no signal and goes off.
//   2. trigger   on the first channel with a signal, at its middle, rising.
//   3. timebase  the frequency from captures at 20 ns/div (the fastest at
//                50 MSa/s), 200 ns/div, 2 us/div, ... up to 20 ms/div: the
//                first one with two periods on the screen gives it; then the
//                timebase that shows about three periods.

#define VERTICAL_TIMEBASE 5e-3f
#define VERTICAL_ITERATIONS 8
#define FIT_DIVISIONS 7.0f
#define CLIP_DIVISIONS (ADC_DIVISIONS - 0.1f)
#define SIGNAL_MIN 0.01f // volts peak to peak at the input connector
#define TIMEBASE_SEARCH_MAX 20e-3f
#define TIMEOUT_MS 15000

typedef enum {
    STEP_IDLE,
    STEP_VERTICAL,
    STEP_TIMEBASE,
} step_t;

static struct {
    step_t step;
    int iterations;
    uint32_t start_ms;
    bool done[NUM_CHANNELS];
    // the peak to peak volts of the channels, from the last vertical capture
    float peak_to_peak[NUM_CHANNELS];
    uint8_t source;
} autoscale;

bool autoscale_is_running(void) {
    return autoscale.step != STEP_IDLE;
}

void autoscale_cancel(void) {
    autoscale.step = STEP_IDLE;
}

void autoscale_start(void) {
    autoscale.step = STEP_VERTICAL;
    autoscale.iterations = 0;
    autoscale.start_ms = hw_tick_ms();

    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        module_ch_t *ch = &module_fields.ch[i];
        autoscale.done[i] = false;
        ch->enabled = true;
        ch->invert = false;
        ch->bw_limit = false;
        if (ch->coupling == MODULE_ENUM_CHANNEL_COUPLING_GND) {
            ch->coupling = MODULE_ENUM_CHANNEL_COUPLING_DC;
        }
        settings_set_scale(i, settings_probe_ratio(i)); // 1 V/div at the connector
        settings_set_offset(i, 0);
    }

    module_fields.acquire_mode = MODULE_ENUM_ACQUIRE_MODE_PEAK;
    module_fields.memory_depth = MODULE_ENUM_MEMORY_DEPTH_AUTO;
    module_fields.trigger_sweep = MODULE_ENUM_TRIGGER_SWEEP_AUTO;
    module_fields.trigger_source = 0;
    module_fields.trigger_coupling = MODULE_ENUM_TRIGGER_COUPLING_DC;
    module_fields.trigger_holdoff = 0;
    module_fields.trigger_noise_reject = false;
    module_fields.timebase_position = 0;
    settings_set_timebase_scale(VERTICAL_TIMEBASE);
    settings_set_trigger_level(0);

    scope_run();
    scope_on_settings_changed();
}

// The min and the max of the points of a channel, false if it has none
static bool get_min_max(uint8_t channel, float *min, float *max) {
    const float *point_min;
    const float *point_max;
    if (!scope_get_screen_points(channel, &point_min, &point_max)) {
        return false;
    }
    *min = INFINITY;
    *max = -INFINITY;
    for (int i = 0; i < TRACE_POINTS; i++) {
        if (!isnan(point_min[i])) {
            if (point_min[i] < *min) {
                *min = point_min[i];
            }
            if (point_max[i] > *max) {
                *max = point_max[i];
            }
        }
    }
    return *min <= *max;
}

// The smallest value of the 1-2-5 sequence that is at least value
static float round_up_125(float value) {
    float rounded = settings_round_125(value);
    return rounded < value * 0.999f ? settings_step_125(rounded, 1) : rounded;
}

static void finish(void) {
    autoscale.step = STEP_IDLE;
    module_fields.acquire_mode = MODULE_ENUM_ACQUIRE_MODE_NORMAL;
    scope_on_settings_changed();
}

static void vertical_capture(void) {
    bool all_done = true;
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        if (autoscale.done[i]) {
            continue;
        }
        float min, max;
        if (!get_min_max(i, &min, &max)) {
            autoscale.done[i] = true;
            continue;
        }

        float probe = settings_probe_ratio(i);
        float scale = module_fields.ch[i].scale;
        float offset = module_fields.ch[i].offset;
        autoscale.peak_to_peak[i] = max - min;

        bool clipped = (max + offset) / scale >= CLIP_DIVISIONS || (min + offset) / scale <= -CLIP_DIVISIONS;
        if (clipped) {
            if (scale >= VOLTS_PER_DIVISION_MAX * probe * 0.999f) {
                autoscale.done[i] = true;
            } else {
                // the signal doesn't fit: much less sensitive, around the middle
                settings_set_scale(i, settings_step_125(scale, 3));
                settings_set_offset(i, 0);
                all_done = false;
            }
            continue;
        }

        float new_scale = round_up_125((max - min) / FIT_DIVISIONS);
        if (new_scale < VOLTS_PER_DIVISION_MIN * probe) {
            new_scale = VOLTS_PER_DIVISION_MIN * probe;
        }
        float new_offset = -(max + min) / 2;
        float moved = fabsf(new_offset - offset) / scale;
        if (fabsf(new_scale - scale) < scale * 0.01f && moved < 0.5f) {
            autoscale.done[i] = true;
            continue;
        }
        settings_set_scale(i, new_scale);
        settings_set_offset(i, new_offset);
        all_done = false;
    }

    if (!all_done && ++autoscale.iterations < VERTICAL_ITERATIONS) {
        scope_on_settings_changed();
        return;
    }

    // the channels with a signal stay on, the trigger is on the first one
    int source = -1;
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        bool signal = autoscale.peak_to_peak[i] / settings_probe_ratio(i) >= SIGNAL_MIN;
        module_fields.ch[i].enabled = signal;
        if (signal && source < 0) {
            source = i;
        }
    }
    if (source < 0) {
        // no signal: the first channel, as after *RST
        source = 0;
        module_fields.ch[0].enabled = true;
        settings_set_scale(0, settings_probe_ratio(0));
        settings_set_offset(0, 0);
    }
    autoscale.source = (uint8_t)source;

    module_fields.trigger_source = source;
    module_fields.trigger_slope = MODULE_ENUM_TRIGGER_SLOPE_RISING;
    settings_set_trigger_level(-module_fields.ch[source].offset);

    module_fields.acquire_mode = MODULE_ENUM_ACQUIRE_MODE_NORMAL;
    autoscale.step = STEP_TIMEBASE;
    settings_set_timebase_scale(settings_timebase_min());
    scope_on_settings_changed();
}

static void timebase_capture(void) {
    uint8_t source = autoscale.source;
    float frequency;
    float amplitude;
    float min, max;
    // two periods on the screen, and the screen shows the whole signal (a
    // part of a slow edge has an amplitude too)
    bool found = measure_get(source, MEASURE_FREQUENCY, &frequency) &&
        measure_get(source, MEASURE_VAMP, &amplitude) &&
        get_min_max(source, &min, &max) &&
        max - min >= 0.5f * autoscale.peak_to_peak[source];

    if (found) {
        float timebase = settings_round_125(3.0f / (HORIZONTAL_DIVISIONS * frequency));
        settings_set_timebase_scale(timebase);
        finish();
        return;
    }

    float timebase = module_fields.timebase_scale;
    if (timebase * 10 > TIMEBASE_SEARCH_MAX * 1.001f) {
        // no period: a DC level
        settings_set_timebase_scale(500e-6f);
        finish();
        return;
    }
    settings_set_timebase_scale(timebase * 10);
    scope_on_settings_changed();
}

void autoscale_on_capture(void) {
    switch (autoscale.step) {
    case STEP_VERTICAL:
        vertical_capture();
        break;
    case STEP_TIMEBASE:
        timebase_capture();
        break;
    default:
        break;
    }
}

void autoscale_tick(void) {
    if (hw_tick_ms() - autoscale.start_ms > TIMEOUT_MS) {
        finish();
    }
}
