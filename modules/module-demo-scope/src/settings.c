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

////////////////////////////////////////////////////////////////////////////////
// The settings of the scope are the fields of the project BB3+ sets, in
// module_fields: a page sets them through the runtime (protocol.c,
// on_field_set), a SCPI command through these functions, and BB3+ restores
// the persistent ones when the module starts. Every value that comes in is
// fitted to what the scope can do before it is stored.

void settings_reset(void) {
    for (int i = 0; i < PROJECT_CHANNELS; i++) {
        module_ch_t *ch = &module_fields.ch[i];
        // every channel of the scope is on: each input has a signal
        ch->enabled = i < NUM_CHANNELS;
        ch->probe = MODULE_ENUM_PROBE_X10;
        ch->scale = 1.0f;
        ch->offset = 0.0f;
        ch->coupling = MODULE_ENUM_CHANNEL_COUPLING_DC;
        ch->bw_limit = false;
        ch->invert = false;
    }

    module_fields.timebase_scale = 500e-6f;
    module_fields.timebase_position = 0.0f;
    module_fields.memory_depth = MODULE_ENUM_MEMORY_DEPTH_AUTO;

    module_fields.trigger_sweep = MODULE_ENUM_TRIGGER_SWEEP_AUTO;
    module_fields.trigger_source = 0;
    module_fields.trigger_slope = MODULE_ENUM_TRIGGER_SLOPE_RISING;
    module_fields.trigger_level = 0.0f;
    module_fields.trigger_coupling = MODULE_ENUM_TRIGGER_COUPLING_DC;
    module_fields.trigger_noise_reject = false;
    module_fields.trigger_holdoff = 0.0f;

    module_fields.acquire_mode = MODULE_ENUM_ACQUIRE_MODE_NORMAL;
    module_fields.average_count = 16;

    static const uint8_t items[NUM_MEASUREMENTS] = {
        MEASURE_FREQUENCY, MEASURE_VPP, MEASURE_FREQUENCY, MEASURE_VPP
    };
    for (int i = 0; i < NUM_MEASUREMENTS; i++) {
        module_fields.meas[i].source = i < 2 ? 0 : 1;
        module_fields.meas[i].item = items[i];
    }

    module_fields.run_state = MODULE_ENUM_RUN_STATE_RUN;
}

////////////////////////////////////////////////////////////////////////////////
// The 1-2-5 sequence: 1, 2, 5, 10, 20, 50, ...

float settings_round_125(float value) {
    if (!(value > 0)) {
        return value;
    }
    float decade = powf(10.0f, floorf(log10f(value)));
    float mantissa = value / decade;
    // the boundaries are the geometric means of the neighbors
    if (mantissa < 1.4142f) {
        mantissa = 1.0f;
    } else if (mantissa < 3.1623f) {
        mantissa = 2.0f;
    } else if (mantissa < 7.0711f) {
        mantissa = 5.0f;
    } else {
        mantissa = 10.0f;
    }
    return mantissa * decade;
}

float settings_step_125(float value, int steps) {
    value = settings_round_125(value);
    for (; steps > 0; steps--) {
        float decade = powf(10.0f, floorf(log10f(value) + 0.001f));
        float mantissa = roundf(value / decade);
        value = (mantissa == 1.0f ? 2.0f : mantissa == 2.0f ? 5.0f : 10.0f) * decade;
    }
    for (; steps < 0; steps++) {
        float decade = powf(10.0f, floorf(log10f(value) + 0.001f));
        float mantissa = roundf(value / decade);
        value = (mantissa == 1.0f ? 0.5f : mantissa == 2.0f ? 1.0f : 2.0f) * decade;
    }
    return value;
}

static float clampf(float value, float min, float max) {
    return value < min ? min : value > max ? max : value;
}

////////////////////////////////////////////////////////////////////////////////
// Channels

float settings_probe_ratio(uint8_t channel) {
    switch (module_fields.ch[channel].probe) {
    case MODULE_ENUM_PROBE_X10:
        return 10.0f;
    case MODULE_ENUM_PROBE_X100:
        return 100.0f;
    default:
        return 1.0f;
    }
}

float settings_scale(uint8_t channel) {
    return module_fields.ch[channel].scale;
}

float settings_offset(uint8_t channel) {
    return module_fields.ch[channel].offset;
}

// The offset range of the front end: the offset DAC has a small range on the
// sensitive scales and a large one behind the input attenuator
static float offset_max(uint8_t channel) {
    float probe = settings_probe_ratio(channel);
    float volts_per_division = module_fields.ch[channel].scale / probe; // at the input connector
    return (volts_per_division < 0.5f ? 2.0f : 40.0f) * probe;
}

void settings_set_scale(uint8_t channel, float value) {
    float probe = settings_probe_ratio(channel);
    module_fields.ch[channel].scale = clampf(value, VOLTS_PER_DIVISION_MIN * probe, VOLTS_PER_DIVISION_MAX * probe);
    // the offset range depends on the scale
    settings_set_offset(channel, module_fields.ch[channel].offset);
}

void settings_set_offset(uint8_t channel, float value) {
    float max = offset_max(channel);
    module_fields.ch[channel].offset = clampf(value, -max, max);
}

// The volts per division and the offset stay the same at the input connector:
// the trace doesn't move, the numbers change with the ratio
void settings_set_probe(uint8_t channel, int32_t probe) {
    float old_ratio = settings_probe_ratio(channel);
    module_fields.ch[channel].probe = probe;
    float ratio = settings_probe_ratio(channel) / old_ratio;
    module_fields.ch[channel].scale *= ratio;
    module_fields.ch[channel].offset *= ratio;
    if (module_fields.trigger_source == channel) {
        module_fields.trigger_level *= ratio;
    }
    settings_set_scale(channel, module_fields.ch[channel].scale);
}

////////////////////////////////////////////////////////////////////////////////
// Timebase

float settings_timebase_min(void) {
    // the smallest value of the 1-2-5 sequence that has a sample in each
    // division: closer, the sin(x)/x interpolation has too little to work with
    float sample_time = (float)(1.0 / SCOPE_MAX_SAMPLE_RATE);
    float value = settings_round_125(sample_time);
    if (value < sample_time * 0.999f) {
        value = settings_step_125(value, 1);
    }
    return value;
}

void settings_set_timebase_scale(float value) {
    module_fields.timebase_scale = clampf(settings_round_125(value), settings_timebase_min(), TIMEBASE_MAX);
    settings_fit();
}

void settings_set_timebase_position(float value) {
    module_fields.timebase_position = value;
    settings_fit();
}

////////////////////////////////////////////////////////////////////////////////
// Trigger and acquisition

void settings_set_trigger_level(float value) {
    module_fields.trigger_level = value;
    settings_fit();
}

void settings_set_trigger_holdoff(float value) {
    module_fields.trigger_holdoff = clampf(value, 0.0f, HOLDOFF_MAX);
}

// a power of two
void settings_set_average_count(int32_t value) {
    int32_t count = AVERAGES_MIN;
    while (count < AVERAGES_MAX && count * 3 / 2 < value) {
        count *= 2;
    }
    module_fields.average_count = count;
}

void settings_fit(void) {
    // the trigger level stays on the screen of its channel (the level of EXT
    // is not used)
    uint8_t source = (uint8_t)module_fields.trigger_source;
    if (source < NUM_CHANNELS) {
        float scale = module_fields.ch[source].scale;
        float offset = module_fields.ch[source].offset;
        float limit = VERTICAL_DIVISIONS / 2 * scale;
        module_fields.trigger_level = clampf(module_fields.trigger_level, -limit - offset, limit - offset);
    }

    // the trigger point can be moved left until the record holds the whole
    // screen before it, and right up to a delay of 10 s (or of the screen)
    float half_screen = HORIZONTAL_DIVISIONS / 2 * module_fields.timebase_scale;
    double rate = scope_get_sample_rate();
    float min = half_screen - (float)(scope_get_memory_per_channel() / rate);
    float max = half_screen > 10.0f ? half_screen : 10.0f;
    if (min > -half_screen) {
        min = -half_screen;
    }
    module_fields.timebase_position = clampf(module_fields.timebase_position, min, max);
}

void settings_changed(void) {
    autoscale_cancel();
    scope_on_settings_changed();
}
