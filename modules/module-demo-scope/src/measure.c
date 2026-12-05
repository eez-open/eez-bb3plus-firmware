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
#include <string.h>

#include "module.h"

////////////////////////////////////////////////////////////////////////////////
// The measurements of the samples on the screen, as a scope makes them:
//
//   - the voltages from all the samples: max, min, average, RMS, and a
//     histogram for the top and the base (the most common levels of the upper
//     and of the lower half: the flat parts of a pulse, not its overshoot)
//   - the times from the crossings of the middle level between the top and
//     the base, with a hysteresis so that noise doesn't make extra crossings,
//     on a copy of at most MEASURE_RECORD_MAX values: the samples, or the min
//     and the max of each group of them in the order they came (a narrow
//     pulse is never lost)
//   - the rise and the fall times between 10 % and 90 % of the amplitude

#define MEASURE_RECORD_MAX 4096
#define HISTOGRAM_BINS 256
#define MAX_EDGES 256

// The hysteresis of the crossings: a part of the amplitude
#define CROSSING_HYSTERESIS 0.1f

// The top (the base) is the most common level of the upper (the lower) half,
// if that level has at least this part of the samples, else the max (the min)
#define FLAT_LEVEL_MIN 0.05f

// The times need a period of at least this many values of the record: a
// shorter one is a signal faster than the record shows it (the min and the
// max of each group of samples cross the middle level each time), so the
// times are not known, as on a scope ("****")
#define MIN_VALUES_PER_PERIOD 4

// The results of a capture
typedef struct {
    bool valid[NUM_MEASURE_ITEMS];
    float value[NUM_MEASURE_ITEMS];
} results_t;

// The results of the last capture, and the samples of the capture being
// measured: its results replace the old ones at its end, so the old ones stay
// until then
typedef struct {
    results_t results;

    bool active;
    float low;
    float high;

    uint32_t count;
    float min;
    float max;
    double sum;
    double sum_squares;
    uint32_t histogram[HISTOGRAM_BINS];

    // the samples in a group, 1: the record has the samples
    uint32_t stride;
    // the time of a value of the record
    double value_time;
    uint32_t group_count;
    uint32_t group_min_index;
    uint32_t group_max_index;
    float group_min;
    float group_max;
    uint32_t record_count;
    float record[MEASURE_RECORD_MAX];
} channel_t;

static channel_t channels[NUM_CHANNELS];

void measure_clear(uint8_t channel) {
    channels[channel].active = false;
    memset(&channels[channel].results, 0, sizeof(results_t));
}

void measure_begin(uint8_t channel, double time_step, uint32_t count, float low, float high) {
    channel_t *c = &channels[channel];
    c->active = true;
    c->low = low;
    c->high = high > low ? high : low + 1.0f;
    c->count = 0;
    c->min = INFINITY;
    c->max = -INFINITY;
    c->sum = 0;
    c->sum_squares = 0;
    memset(c->histogram, 0, sizeof(c->histogram));
    uint32_t groups = MEASURE_RECORD_MAX / 2;
    c->stride = count > MEASURE_RECORD_MAX ? (count + groups - 1) / groups : 1;
    c->value_time = c->stride == 1 ? time_step : time_step * c->stride / 2;
    c->group_count = 0;
    c->record_count = 0;
}

static void add_group(channel_t *c) {
    if (c->group_count == 0) {
        return;
    }
    if (c->record_count + 2 <= MEASURE_RECORD_MAX) {
        bool min_first = c->group_min_index <= c->group_max_index;
        c->record[c->record_count++] = min_first ? c->group_min : c->group_max;
        c->record[c->record_count++] = min_first ? c->group_max : c->group_min;
    }
    c->group_count = 0;
}

void measure_add(uint8_t channel, float volts) {
    channel_t *c = &channels[channel];
    if (!c->active) {
        return;
    }
    c->count++;
    if (volts < c->min) {
        c->min = volts;
    }
    if (volts > c->max) {
        c->max = volts;
    }
    c->sum += volts;
    c->sum_squares += (double)volts * volts;

    int bin = (int)((volts - c->low) / (c->high - c->low) * HISTOGRAM_BINS);
    if (bin < 0) {
        bin = 0;
    } else if (bin >= HISTOGRAM_BINS) {
        bin = HISTOGRAM_BINS - 1;
    }
    c->histogram[bin]++;

    if (c->stride == 1) {
        if (c->record_count < MEASURE_RECORD_MAX) {
            c->record[c->record_count++] = volts;
        }
        return;
    }
    if (c->group_count == 0 || volts < c->group_min) {
        c->group_min = volts;
        c->group_min_index = c->group_count;
    }
    if (c->group_count == 0 || volts > c->group_max) {
        c->group_max = volts;
        c->group_max_index = c->group_count;
    }
    if (++c->group_count == c->stride) {
        add_group(c);
    }
}

static float bin_center(const channel_t *c, int bin) {
    return c->low + (bin + 0.5f) * (c->high - c->low) / HISTOGRAM_BINS;
}

// The most common level between the bins first and last, or fallback
static float find_flat_level(const channel_t *c, int first, int last, float fallback) {
    uint32_t best = 0;
    uint32_t total = 0;
    int best_bin = -1;
    for (int i = first; i <= last; i++) {
        total += c->histogram[i];
        if (c->histogram[i] > best) {
            best = c->histogram[i];
            best_bin = i;
        }
    }
    if (best_bin < 0 || best < FLAT_LEVEL_MIN * total) {
        return fallback;
    }
    return bin_center(c, best_bin);
}

// The time where the record crosses level between the samples i - 1 and i
static double crossing_time(const channel_t *c, uint32_t i, float level) {
    float a = c->record[i - 1];
    float b = c->record[i];
    double fraction = b != a ? (level - a) / (b - a) : 0.5;
    if (fraction < 0) {
        fraction = 0;
    } else if (fraction > 1) {
        fraction = 1;
    }
    return (i - 1 + fraction) * c->value_time;
}

// The time from the last crossing of from before the sample edge to the
// first crossing of to after it, within the samples first .. last; negative
// if there is none
static double transition_time(const channel_t *c, uint32_t edge, uint32_t first, uint32_t last, float from, float to, bool rising) {
    int64_t start = -1;
    for (int64_t i = edge; i > (int64_t)first; i--) {
        bool past = rising ? c->record[i - 1] <= from : c->record[i - 1] >= from;
        if (past) {
            start = i;
            break;
        }
    }
    int64_t end = -1;
    for (uint32_t i = edge; i <= last; i++) {
        bool past = rising ? c->record[i] >= to : c->record[i] <= to;
        if (past) {
            end = i;
            break;
        }
    }
    if (start < 1 || end < 1) {
        return -1;
    }
    return crossing_time(c, (uint32_t)end, to) - crossing_time(c, (uint32_t)start, from);
}

static void set_result(results_t *r, measure_item_t item, double value) {
    r->value[item] = (float)value;
    r->valid[item] = isfinite(value);
}

static void compute(const channel_t *c, results_t *r) {
    if (c->count == 0) {
        return;
    }

    set_result(r, MEASURE_VMAX, c->max);
    set_result(r, MEASURE_VMIN, c->min);
    set_result(r, MEASURE_VPP, c->max - c->min);
    set_result(r, MEASURE_VAVG, c->sum / c->count);
    set_result(r, MEASURE_VRMS, sqrt(c->sum_squares / c->count));

    int min_bin = (int)((c->min - c->low) / (c->high - c->low) * HISTOGRAM_BINS);
    int max_bin = (int)((c->max - c->low) / (c->high - c->low) * HISTOGRAM_BINS);
    min_bin = min_bin < 0 ? 0 : min_bin >= HISTOGRAM_BINS ? HISTOGRAM_BINS - 1 : min_bin;
    max_bin = max_bin < 0 ? 0 : max_bin >= HISTOGRAM_BINS ? HISTOGRAM_BINS - 1 : max_bin;
    int middle_bin = (min_bin + max_bin) / 2;
    float top = find_flat_level(c, middle_bin + 1, max_bin, c->max);
    float base = find_flat_level(c, min_bin, middle_bin, c->min);
    float amplitude = top - base;
    set_result(r, MEASURE_VTOP, top);
    set_result(r, MEASURE_VBASE, base);
    set_result(r, MEASURE_VAMP, amplitude);

    // the times: from the crossings of the middle level, a signal with an
    // amplitude above the resolution of the histogram
    if (!(amplitude > 2 * (c->high - c->low) / HISTOGRAM_BINS) || c->record_count < 3) {
        return;
    }

    float middle = (top + base) / 2;
    float hysteresis = CROSSING_HYSTERESIS * amplitude;
    float level_10 = base + 0.1f * amplitude;
    float level_90 = base + 0.9f * amplitude;

    // the edges: the sample after the crossing of the middle level
    static uint32_t rising[MAX_EDGES];
    static uint32_t falling[MAX_EDGES];
    uint32_t num_rising = 0;
    uint32_t num_falling = 0;
    // 1 above the band of the hysteresis, -1 below it, 0 not known yet
    int state = 0;
    uint32_t last_crossing = 0;
    for (uint32_t i = 0; i < c->record_count; i++) {
        float v = c->record[i];
        if (i > 0 && (c->record[i - 1] < middle) != (v < middle)) {
            last_crossing = i;
        }
        if (v > middle + hysteresis / 2 && state != 1) {
            if (state == -1 && last_crossing > 0 && num_rising < MAX_EDGES) {
                rising[num_rising++] = last_crossing;
            }
            state = 1;
        } else if (v < middle - hysteresis / 2 && state != -1) {
            if (state == 1 && last_crossing > 0 && num_falling < MAX_EDGES) {
                falling[num_falling++] = last_crossing;
            }
            state = -1;
        }
    }

    // the period: from the first to the last rising edge (or falling, if
    // there are more of them)
    double period = NAN;
    if (num_rising >= 2 && num_rising >= num_falling) {
        period = (crossing_time(c, rising[num_rising - 1], middle) - crossing_time(c, rising[0], middle)) / (num_rising - 1);
    } else if (num_falling >= 2) {
        period = (crossing_time(c, falling[num_falling - 1], middle) - crossing_time(c, falling[0], middle)) / (num_falling - 1);
    }
    if (period < MIN_VALUES_PER_PERIOD * c->value_time) {
        return;
    }
    if (period > 0) {
        set_result(r, MEASURE_PERIOD, period);
        set_result(r, MEASURE_FREQUENCY, 1.0 / period);
    }

    // the widths: a rising edge to the next falling edge and the other way
    double positive = 0;
    uint32_t num_positive = 0;
    double negative = 0;
    uint32_t num_negative = 0;
    for (uint32_t i = 0, j = 0; i < num_rising; i++) {
        while (j < num_falling && falling[j] < rising[i]) {
            j++;
        }
        if (j < num_falling) {
            positive += crossing_time(c, falling[j], middle) - crossing_time(c, rising[i], middle);
            num_positive++;
        }
    }
    for (uint32_t i = 0, j = 0; i < num_falling; i++) {
        while (j < num_rising && rising[j] < falling[i]) {
            j++;
        }
        if (j < num_rising) {
            negative += crossing_time(c, rising[j], middle) - crossing_time(c, falling[i], middle);
            num_negative++;
        }
    }
    if (num_positive > 0) {
        set_result(r, MEASURE_POSITIVE_WIDTH, positive / num_positive);
    }
    if (num_negative > 0) {
        set_result(r, MEASURE_NEGATIVE_WIDTH, negative / num_negative);
    }
    if (num_positive > 0 && num_negative > 0) {
        double width = positive / num_positive;
        set_result(r, MEASURE_POSITIVE_DUTY, 100.0 * width / (width + negative / num_negative));
    }

    // the rise and the fall times, within the edges around each edge
    double rise = 0;
    uint32_t num_rise = 0;
    for (uint32_t i = 0; i < num_rising; i++) {
        uint32_t first = 0;
        uint32_t last = c->record_count - 1;
        for (uint32_t j = 0; j < num_falling; j++) {
            if (falling[j] < rising[i]) {
                first = falling[j];
            } else {
                last = falling[j];
                break;
            }
        }
        double time = transition_time(c, rising[i], first, last, level_10, level_90, true);
        if (time >= 0) {
            rise += time;
            num_rise++;
        }
    }
    if (num_rise > 0) {
        set_result(r, MEASURE_RISE_TIME, rise / num_rise);
    }

    double fall = 0;
    uint32_t num_fall = 0;
    for (uint32_t i = 0; i < num_falling; i++) {
        uint32_t first = 0;
        uint32_t last = c->record_count - 1;
        for (uint32_t j = 0; j < num_rising; j++) {
            if (rising[j] < falling[i]) {
                first = rising[j];
            } else {
                last = rising[j];
                break;
            }
        }
        double time = transition_time(c, falling[i], first, last, level_90, level_10, false);
        if (time >= 0) {
            fall += time;
            num_fall++;
        }
    }
    if (num_fall > 0) {
        set_result(r, MEASURE_FALL_TIME, fall / num_fall);
    }
}

void measure_end(uint8_t channel) {
    channel_t *c = &channels[channel];
    if (!c->active) {
        return;
    }
    c->active = false;
    add_group(c);
    results_t results;
    memset(&results, 0, sizeof(results));
    compute(c, &results);
    c->results = results;
}

bool measure_get(uint8_t channel, measure_item_t item, float *value) {
    if (channel >= NUM_CHANNELS || item >= NUM_MEASURE_ITEMS || !channels[channel].results.valid[item]) {
        return false;
    }
    *value = channels[channel].results.value[item];
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// The fields of the measurements on the pages: a value in the field of its
// unit, and kind says which one it is (or that there is none)

static int32_t get_kind(measure_item_t item) {
    switch (item) {
    case MEASURE_FREQUENCY:
        return MODULE_ENUM_MEASURE_KIND_HERTZ;
    case MEASURE_PERIOD:
    case MEASURE_POSITIVE_WIDTH:
    case MEASURE_NEGATIVE_WIDTH:
    case MEASURE_RISE_TIME:
    case MEASURE_FALL_TIME:
        return MODULE_ENUM_MEASURE_KIND_SECONDS;
    case MEASURE_POSITIVE_DUTY:
        return MODULE_ENUM_MEASURE_KIND_PERCENT;
    default:
        return MODULE_ENUM_MEASURE_KIND_VOLTS;
    }
}

// The value shown on the pages: four significant digits, as the screen of a
// scope shows them (MEASure? gives all of them)
#define SHOWN_DIGITS 4

static float round_shown(float value) {
    if (value == 0.0f || !isfinite(value)) {
        return value;
    }
    double scale = pow(10.0, SHOWN_DIGITS - 1 - (int)floor(log10(fabs(value))));
    return (float)(round(value * scale) / scale);
}

void measure_update_fields(void) {
    for (int i = 0; i < NUM_MEASUREMENTS; i++) {
        module_meas_t *meas = &module_fields.meas[i];
        uint8_t source = (uint8_t)meas->source;
        measure_item_t item = (measure_item_t)meas->item;
        float value;
        if (source >= NUM_CHANNELS || !module_fields.ch[source].enabled || !measure_get(source, item, &value)) {
            meas->kind = MODULE_ENUM_MEASURE_KIND_NONE;
            continue;
        }
        meas->kind = get_kind(item);
        value = round_shown(value);
        switch (meas->kind) {
        case MODULE_ENUM_MEASURE_KIND_HERTZ:
            meas->hertz = value;
            break;
        case MODULE_ENUM_MEASURE_KIND_SECONDS:
            meas->seconds = value;
            break;
        case MODULE_ENUM_MEASURE_KIND_PERCENT:
            meas->percent = value;
            break;
        default:
            meas->volts = value;
            break;
        }
    }
}
