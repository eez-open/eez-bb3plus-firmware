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

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../module.h"
#include "../hw.h"
#include "ain.h"
#include "../readings.h"
#include "../acan.h"
#include "../cal.h"

////////////////////////////////////////////////////////////////////////////////
// Analog inputs AIN1 .. AIN4 of AFE3+: ranges (AFE outputs and ADC PGA gain),
// moving average and auto range. The AIN samples come from readings.c
// (readings_tick) through ain_on_samples().

// the measured values (ain_get_value) and the time of their last sample
static float ain_values[AIN_NUM_CHANNELS] = { NAN, NAN, NAN, NAN };
static uint32_t ain_value_ticks[AIN_NUM_CHANNELS];

// A channel without a valid sample for this long has no value: the ADC doesn't
// convert (reset by a glitch, it starts again), or it can't be read. Longer than
// a range switch (about 15 ms), the last value stays while it lasts.
#define VALUE_TIMEOUT_MS 100

static uint8_t afe_id = AFE_ID_UNKNOWN;

static uint32_t line_frequency = 50;

////////////////////////////////////////////////////////////////////////////////
// Ranges. Full scale of each range is the input that AFE maps to the ADC full
// scale (+-VREF) with PGA gain 1, so the measured full scale of the range is
// full_scale / gain. Values are not calibrated.

typedef struct {
    float nominal; // the range as the pages show it, e.g. 50 for +-50 V
    float full_scale;
    uint8_t gain; // ADC PGA gain
    uint8_t ioexp_outputs;
    uint8_t relay_outputs;
} range_t;

typedef struct {
    bool is_current; // measures current, else voltage
    // IOEXP and relay driver outputs used by this channel
    uint8_t ioexp_mask;
    uint8_t relay_mask;
    // switch the new range on before the old one off (current channels, so
    // the current path is never interrupted)
    bool make_before_break;
    uint8_t num_ranges;
    range_t ranges[AIN_MAX_NUM_RANGES];
} channel_ranges_t;

/*
The ranges (nominal), the AFE outputs and the ADC PGA gains:

AIN1
    +-50V  USEL#1=0                                     gain x1
    +-450V USEL#1=1                                     gain x1

AIN2
    +-1A   ISEL5#2=0, ISEL#2=1                          gain x1
    +-5A   ISEL5#2=1, ISEL#2=0                          gain x2

AIN3
    +-2.4V USEL1#3=1, USEL20#3=0, USEL100#3=0           gain x1
    +-48V  USEL1#3=0, USEL20#3=1, USEL100#3=0           gain x1
    +-240V USEL1#3=0, USEL20#3=0, USEL100#3=1           gain x1

AIN4
    +-24mA ISEL5#4=0, ISEL#4=1, ISEL_LOW#4=1, ISEL_MID#4=0   gain x1
    +-1A   ISEL5#4=0, ISEL#4=1, ISEL_LOW#4=0, ISEL_MID#4=1   gain x2
    +-5A   ISEL5#4=1, ISEL#4=0, ISEL_LOW#4=0, ISEL_MID#4=1   gain x12

Gains are from the AFE3+ schematic notes. The full scale constants are not
final yet (to be checked with the hardware).
*/

static const channel_ranges_t channel_ranges[AIN_NUM_CHANNELS] = {
    // AIN1
    {
        false,
        AFE3_IOEXP_USEL_1,
        0,
        false,
        AIN1_NUM_RANGES,
        {
            { 50.0f,  66.655f, 1, 0,                 0 },
            { 450.0f, 580.94f, 1, AFE3_IOEXP_USEL_1, 0 },
        }
    },
    // AIN2
    {
        true,
        0,
        AFE3_RELAY_ISEL5_2 | AFE3_RELAY_ISEL_2,
        true,
        AIN2_NUM_RANGES,
        {
            { 1.0f, 1.4634f, 1, 0, AFE3_RELAY_ISEL_2 },
            { 5.0f, 13.303f, 2, 0, AFE3_RELAY_ISEL5_2 },
        }
    },
    // AIN3
    {
        false,
        AFE3_IOEXP_USEL1_3 | AFE3_IOEXP_USEL20_3 | AFE3_IOEXP_USEL100_3,
        0,
        false,
        AIN3_NUM_RANGES,
        {
            { 2.4f,   2.4f,   1, AFE3_IOEXP_USEL1_3,   0 },
            { 48.0f,  48.0f,  1, AFE3_IOEXP_USEL20_3,  0 },
            { 240.0f, 240.0f, 1, AFE3_IOEXP_USEL100_3, 0 },
        }
    },
    // AIN4
    {
        true,
        AFE3_IOEXP_ISEL_LOW_4 | AFE3_IOEXP_ISEL_MID_4,
        AFE3_RELAY_ISEL5_4 | AFE3_RELAY_ISEL_4,
        true,
        AIN4_NUM_RANGES,
        {
            { 0.024f, 0.07272f, 1,  AFE3_IOEXP_ISEL_LOW_4, AFE3_RELAY_ISEL_4 },
            { 1.0f,   12.0f,    2,  AFE3_IOEXP_ISEL_MID_4, AFE3_RELAY_ISEL_4 },
            { 5.0f,   240.0f,   12, AFE3_IOEXP_ISEL_MID_4, AFE3_RELAY_ISEL5_4 },
        }
    },
};

// time for the relays to switch when changing the range of the current
// channel (make before break)
#define RELAY_SWITCH_TIME_MS 10

// samples ignored after the range change (relays, AFE and ADC filter
// settling)
#define RANGE_SETTLE_SAMPLES 5

// The ranges of each channel with the ADC readings (readings.c) they apply to,
// the newest last: the field sample streams convert the readings later than
// they are taken. The readings taken while the range switches and settles are
// stored as not valid (readings_invalidate_begin, readings_invalidate_end).
#define RANGE_HISTORY_SIZE 4

typedef struct {
    // first reading of the switch to the range
    uint32_t begin;
    uint8_t range;
} range_history_t;

static range_history_t range_history[AIN_NUM_CHANNELS][RANGE_HISTORY_SIZE];
static uint8_t range_history_count[AIN_NUM_CHANNELS];

// Auto range: the next higher range is selected when AUTO_RANGE_UP_SAMPLES
// samples in a row are above AUTO_RANGE_UP_THRESHOLD of the full scale, the
// next lower range when AUTO_RANGE_DOWN_SAMPLES samples in a row are below
// AUTO_RANGE_DOWN_THRESHOLD of the lower range full scale.
#define AUTO_RANGE_UP_THRESHOLD 0.95f
#define AUTO_RANGE_UP_SAMPLES 2
#define AUTO_RANGE_DOWN_THRESHOLD 0.8f
#define AUTO_RANGE_DOWN_SAMPLES 50


////////////////////////////////////////////////////////////////////////////////
// Moving average of the last size ADC values of each channel

typedef struct {
    int32_t values[AIN_AVERAGE_MAX_SIZE];
    int64_t sum;
    uint32_t size;  // window size
    uint32_t count; // number of values in the window, at most size
    uint32_t index; // where the next value goes
} moving_average_t;

static void moving_average_reset(moving_average_t *average) {
    average->sum = 0;
    average->count = 0;
    average->index = 0;
}

// Adds the value and returns the average of the values in the window.
static int32_t moving_average_add(moving_average_t *average, int32_t value) {
    if (average->count == average->size) {
        // window full, the oldest value drops out
        average->sum -= average->values[average->index];
    } else {
        average->count++;
    }

    average->values[average->index] = value;
    average->sum += value;
    if (++average->index == average->size) {
        average->index = 0;
    }

    return (int32_t)(average->sum / (int64_t)average->count);
}

////////////////////////////////////////////////////////////////////////////////

typedef struct {
    uint8_t range; // AIN_RANGE_NOT_SET until set
    bool auto_range;
    uint32_t auto_up_count;
    uint32_t auto_down_count;
    float nplc;
    moving_average_t average;
} ain_t;

static ain_t ain[AIN_NUM_CHANNELS];

// The channel has no value until its next sample, its average starts again.
static void clear_value(uint8_t channel) {
    ain_values[channel] = NAN;
    moving_average_reset(&ain[channel].average);
    ain[channel].auto_up_count = 0;
    ain[channel].auto_down_count = 0;
    acan_on_no_value(channel);
}

// measured full scale of the range
static float get_full_scale(uint8_t channel, uint8_t range) {
    const range_t *r = &channel_ranges[channel].ranges[range];
    return r->full_scale / r->gain;
}

// Converts ADC value to the channel value (V or A) in the selected range.
static float raw_to_value(uint8_t channel, int32_t raw) {
    return raw * get_full_scale(channel, ain[channel].range) / (float)ADC_FULL_SCALE;
}

// The readings from begin are in the range.
static void range_history_push(uint8_t channel, uint32_t begin, uint8_t range) {
    range_history_t *history = range_history[channel];
    if (range_history_count[channel] == RANGE_HISTORY_SIZE) {
        memmove(history, history + 1, (RANGE_HISTORY_SIZE - 1) * sizeof(range_history_t));
        range_history_count[channel]--;
    }
    history[range_history_count[channel]].begin = begin;
    history[range_history_count[channel]].range = range;
    range_history_count[channel]++;
}

// Keeps the ranges only as far back as the readings kept: the newest range set
// before the oldest reading kept begins at that reading, the ones before it are
// dropped. So the readings and the begins range_history_find compares are less
// than the readings kept apart, whatever the time since a range switch (the
// reading numbers wrap around). ain_on_samples calls it.
static void prune_range_history(void) {
    uint32_t oldest = readings_oldest();
    uint32_t taken = readings_taken();
    uint32_t kept = taken - oldest;
    for (uint8_t channel = 0; channel < AIN_NUM_CHANNELS; channel++) {
        range_history_t *history = range_history[channel];
        int i = range_history_count[channel] - 1;
        while (i >= 0 && taken - history[i].begin <= kept) {
            i--;
        }
        if (i < 0) {
            continue;
        }
        history[i].begin = oldest;
        if (i > 0) {
            memmove(history, history + i, (range_history_count[channel] - i) * sizeof(range_history_t));
            range_history_count[channel] -= (uint8_t)i;
        }
    }
}

// The history entry of the reading, one taken and kept, and the next one, NULL
// if none. The readings are compared by the readings taken since them, the
// begins are newer than the oldest reading kept (prune_range_history).
static const range_history_t *range_history_find(uint8_t channel, uint32_t seq, const range_history_t **next) {
    *next = NULL;
    uint32_t taken = readings_taken();
    uint32_t age = taken - seq;
    int i = range_history_count[channel] - 1;
    while (i >= 0 && age > taken - range_history[channel][i].begin) {
        *next = &range_history[channel][i];
        i--;
    }
    return i >= 0 ? &range_history[channel][i] : NULL;
}

// The readings from the first one not processed yet (readings_tick) are not
// valid from now, until the range settles after the switch.
static void range_switch_begin(uint8_t channel, uint8_t range) {
    uint32_t begin = readings_get_processed_seq();
    range_history_push(channel, begin, range);
    readings_invalidate_begin(channel, begin);
}

// The switch ends with the range of the channel, AIN_RANGE_NOT_SET if it
// failed (the readings from the switch on are not converted then). The next
// readings are not valid either, the range settles.
static void range_switch_end(uint8_t channel, uint8_t range) {
    range_history[channel][range_history_count[channel] - 1].range = range;
    ain[channel].range = range;
    readings_invalidate_end(channel, RANGE_SETTLE_SAMPLES * readings_get_window_readings());
}

bool ain_get_transform(uint8_t channel, uint32_t seq, float *offset, float *scale, uint32_t *end_seq, bool *has_end) {
    if (channel >= AIN_NUM_CHANNELS) {
        return false;
    }
    const range_history_t *next;
    const range_history_t *entry = range_history_find(channel, seq, &next);
    uint8_t range = entry ? entry->range : ain[channel].range;
    if (range == AIN_RANGE_NOT_SET) {
        return false;
    }
    *has_end = next != NULL;
    if (next) {
        *end_seq = next->begin;
    }
    // the calibration is linear
    float value_0 = cal_ain_value(channel, range, 0);
    float value_1 = cal_ain_value(channel, range, 1);
    *offset = value_0;
    *scale = (value_1 - value_0) * get_full_scale(channel, range) / (float)ADC_FULL_SCALE;
    return true;
}

static bool set_afe_outputs(uint8_t ioexp_outputs, uint8_t relay_outputs) {
    bool ok = true;
    if (ioexp_outputs != hw_afe3_ioexp_get_outputs()) {
        ok &= hw_afe3_ioexp_set_outputs(ioexp_outputs);
    }
    if (relay_outputs != hw_afe3_relay_get_outputs()) {
        ok &= hw_afe3_relay_set_outputs(relay_outputs);
    }
    return ok;
}

// Switches the AFE outputs and the ADC gain to the range, false if a write
// failed.
static bool set_range_outputs(uint8_t channel, uint8_t range) {
    const channel_ranges_t *ranges = &channel_ranges[channel];
    const range_t *new_range = &ranges->ranges[range];

    // outputs of the other channels are not changed
    uint8_t ioexp_outputs = (hw_afe3_ioexp_get_outputs() & ~ranges->ioexp_mask) | new_range->ioexp_outputs;
    uint8_t relay_outputs = (hw_afe3_relay_get_outputs() & ~ranges->relay_mask) | new_range->relay_outputs;

    if (ranges->make_before_break && ain[channel].range != AIN_RANGE_NOT_SET) {
        // both the old and the new range on, then the old one off
        if (!set_afe_outputs(hw_afe3_ioexp_get_outputs() | new_range->ioexp_outputs, hw_afe3_relay_get_outputs() | new_range->relay_outputs)) {
            return false;
        }
        hw_delay_ms(RELAY_SWITCH_TIME_MS);
    }

    return set_afe_outputs(ioexp_outputs, relay_outputs) && hw_adc_set_gain(channel, new_range->gain);
}

// Switches the channel to the range. If that fails, the AFE and the ADC can be
// switched in part, so the range is not known: AIN_RANGE_NOT_SET, as when the
// first switch in ain_init fails. The channel has no values until its range is
// set again.
static bool select_range(uint8_t channel, uint8_t range) {
    range_switch_begin(channel, range);
    bool ok = set_range_outputs(channel, range);
    range_switch_end(channel, ok ? range : AIN_RANGE_NOT_SET);

    ain_t *a = &ain[channel];

    // values measured in the old range are not valid anymore
    moving_average_reset(&a->average);
    a->auto_up_count = 0;
    a->auto_down_count = 0;

    return ok;
}

// Returns true if the range was changed (the sample is dropped).
static bool auto_range(uint8_t channel, int32_t raw) {
    ain_t *a = &ain[channel];
    uint8_t num_ranges = channel_ranges[channel].num_ranges;

    if (a->range + 1 < num_ranges && (float)labs(raw) >= AUTO_RANGE_UP_THRESHOLD * ADC_FULL_SCALE) {
        if (++a->auto_up_count >= AUTO_RANGE_UP_SAMPLES) {
            select_range(channel, a->range + 1);
            return true;
        }
    } else {
        a->auto_up_count = 0;
    }

    if (a->range > 0 && fabsf(raw_to_value(channel, raw)) < AUTO_RANGE_DOWN_THRESHOLD * get_full_scale(channel, a->range - 1)) {
        if (++a->auto_down_count >= AUTO_RANGE_DOWN_SAMPLES) {
            select_range(channel, a->range - 1);
            return true;
        }
    } else {
        a->auto_down_count = 0;
    }

    return false;
}

////////////////////////////////////////////////////////////////////////////////

bool ain_init(void) {
    for (uint8_t i = 0; i < AIN_NUM_CHANNELS; i++) {
        ain[i].range = AIN_RANGE_NOT_SET;
        ain[i].auto_range = false;
        ain_set_average_size(i, AIN_AVERAGE_DEFAULT_SIZE);
        ain_values[i] = NAN;
    }

    uint8_t inputs;
    if (!hw_ioexp1_read_inputs(&inputs)) {
        afe_id = AFE_ID_UNKNOWN;
        return false;
    }
    afe_id = (inputs & IOEXP1_AFE_ID0 ? 0b01 : 0) | (inputs & IOEXP1_AFE_ID1 ? 0b10 : 0);
    if (afe_id != AFE_ID_AFE3PLUS) {
        return false;
    }

    // AFE: all outputs off
    bool ok = true;
    ok &= hw_afe3_ioexp_init();
    ok &= hw_afe3_relay_init();

    for (uint8_t i = 0; i < AIN_NUM_CHANNELS; i++) {
        ok &= ain_set_range(i, AIN_RANGE_AUTO);
    }

    return ok;
}

uint8_t ain_get_afe_id(void) {
    return afe_id;
}

bool ain_is_afe_present(void) {
    return afe_id == AFE_ID_AFE3PLUS;
}

bool ain_restore(void) {
    if (!ain_is_afe_present()) {
        return false;
    }

    bool ok = true;
    ok &= hw_afe3_ioexp_init();
    ok &= hw_afe3_relay_init();

    // outputs of all the selected ranges at once, ADC gains are kept by the
    // ADC driver
    uint8_t ioexp_outputs = 0;
    uint8_t relay_outputs = 0;
    for (uint8_t i = 0; i < AIN_NUM_CHANNELS; i++) {
        if (ain[i].range != AIN_RANGE_NOT_SET) {
            ioexp_outputs |= channel_ranges[i].ranges[ain[i].range].ioexp_outputs;
            relay_outputs |= channel_ranges[i].ranges[ain[i].range].relay_outputs;
            moving_average_reset(&ain[i].average);
            range_switch_begin(i, ain[i].range);
        }
    }
    ok &= set_afe_outputs(ioexp_outputs, relay_outputs);

    // the ranges are not known if a write failed (select_range)
    for (uint8_t i = 0; i < AIN_NUM_CHANNELS; i++) {
        if (ain[i].range != AIN_RANGE_NOT_SET) {
            range_switch_end(i, ok ? ain[i].range : AIN_RANGE_NOT_SET);
        }
    }

    return ok;
}

void ain_on_samples(const int32_t raw[AIN_NUM_CHANNELS], const bool valid[AIN_NUM_CHANNELS]) {
    // the calibrated values of the sample for the AC analysis, NAN if not
    // valid
    float instant[AIN_NUM_CHANNELS];

    prune_range_history();

    for (uint8_t i = 0; i < AIN_NUM_CHANNELS; i++) {
        ain_t *a = &ain[i];
        instant[i] = NAN;

        if (a->range == AIN_RANGE_NOT_SET) {
            clear_value(i);
            continue;
        }

        // e.g. the range switches and settles
        if (!valid[i]) {
            continue;
        }

        if (a->auto_range && auto_range(i, raw[i])) {
            continue;
        }

        instant[i] = cal_ain_value(i, a->range, raw_to_value(i, raw[i]));
        ain_values[i] = cal_ain_value(i, a->range, raw_to_value(i, moving_average_add(&a->average, raw[i])));
        ain_value_ticks[i] = hw_tick_ms();
    }

    acan_on_sample(instant);
}

void ain_tick(void) {
    for (uint8_t i = 0; i < AIN_NUM_CHANNELS; i++) {
        if (!isnan(ain_values[i]) && hw_tick_ms() - ain_value_ticks[i] > VALUE_TIMEOUT_MS) {
            clear_value(i);
        }
    }
}

float ain_get_value(uint8_t channel) {
    return channel < AIN_NUM_CHANNELS ? ain_values[channel] : NAN;
}

bool ain_set_range(uint8_t channel, uint8_t range) {
    if (channel >= AIN_NUM_CHANNELS || !ain_is_afe_present()) {
        return false;
    }

    uint8_t num_ranges = channel_ranges[channel].num_ranges;

    if (range == AIN_RANGE_AUTO) {
        ain[channel].auto_range = true;
        // starts from the highest range
        if (ain[channel].range == AIN_RANGE_NOT_SET) {
            return select_range(channel, num_ranges - 1);
        }
        return true;
    }

    if (range >= num_ranges) {
        return false;
    }

    ain[channel].auto_range = false;
    if (range == ain[channel].range) {
        return true;
    }
    return select_range(channel, range);
}

bool ain_is_range_setting(uint8_t channel, int32_t setting) {
    return channel < AIN_NUM_CHANNELS && setting >= 0 && setting <= channel_ranges[channel].num_ranges;
}

uint8_t ain_get_range_setting(uint8_t channel) {
    uint8_t range = ain_get_range(channel);
    return ain_is_auto_range(channel) || range == AIN_RANGE_NOT_SET ? 0 : (uint8_t)(range + 1);
}

bool ain_set_range_setting(uint8_t channel, int32_t setting) {
    if (!ain_is_range_setting(channel, setting)) {
        return false;
    }
    return ain_set_range(channel, setting == 0 ? AIN_RANGE_AUTO : (uint8_t)(setting - 1));
}

uint8_t ain_get_range(uint8_t channel) {
    return channel < AIN_NUM_CHANNELS ? ain[channel].range : AIN_RANGE_NOT_SET;
}

bool ain_is_auto_range(uint8_t channel) {
    return channel < AIN_NUM_CHANNELS && ain[channel].auto_range;
}

uint8_t ain_get_num_ranges(uint8_t channel) {
    return channel < AIN_NUM_CHANNELS ? channel_ranges[channel].num_ranges : 0;
}

bool ain_is_current(uint8_t channel) {
    return channel < AIN_NUM_CHANNELS && channel_ranges[channel].is_current;
}

float ain_get_nominal_range(uint8_t channel, uint8_t range) {
    if (channel >= AIN_NUM_CHANNELS || range >= channel_ranges[channel].num_ranges) {
        return NAN;
    }
    return channel_ranges[channel].ranges[range].nominal;
}

float ain_get_full_scale(uint8_t channel, uint8_t range) {
    if (channel >= AIN_NUM_CHANNELS || range >= channel_ranges[channel].num_ranges) {
        return NAN;
    }
    return get_full_scale(channel, range);
}

////////////////////////////////////////////////////////////////////////////////

static void set_average_size(uint8_t channel, uint32_t size) {
    ain[channel].average.size = size;
    moving_average_reset(&ain[channel].average);
}

bool ain_set_average_size(uint8_t channel, uint32_t size) {
    if (channel >= AIN_NUM_CHANNELS || size < 1 || size > AIN_AVERAGE_MAX_SIZE) {
        return false;
    }
    set_average_size(channel, size);
    ain[channel].nplc = (float)size * line_frequency / AIN_SAMPLE_RATE;
    return true;
}

uint32_t ain_get_average_size(uint8_t channel) {
    return channel < AIN_NUM_CHANNELS ? ain[channel].average.size : 0;
}

static uint32_t nplc_to_size(float nplc) {
    uint32_t size = (uint32_t)lroundf(nplc * AIN_SAMPLE_RATE / line_frequency);
    return size < 1 ? 1 : size > AIN_AVERAGE_MAX_SIZE ? AIN_AVERAGE_MAX_SIZE : size;
}

bool ain_set_nplc(uint8_t channel, float nplc) {
    if (channel >= AIN_NUM_CHANNELS || !(nplc >= 0 && nplc <= AIN_NPLC_MAX)) {
        return false;
    }
    set_average_size(channel, nplc_to_size(nplc));
    ain[channel].nplc = nplc;
    return true;
}

float ain_get_nplc(uint8_t channel) {
    return channel < AIN_NUM_CHANNELS ? ain[channel].nplc : NAN;
}

bool ain_set_line_frequency(uint32_t frequency) {
    if (frequency != 50 && frequency != 60) {
        return false;
    }
    line_frequency = frequency;
    for (uint8_t i = 0; i < AIN_NUM_CHANNELS; i++) {
        set_average_size(i, nplc_to_size(ain[i].nplc));
    }
    return true;
}

uint32_t ain_get_line_frequency(void) {
    return line_frequency;
}
