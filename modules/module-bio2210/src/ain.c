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

#include <math.h>

#include "module.h"
#include "hw.h"
#include "ain.h"
#include "cal.h"
#include "readings.h"
#include "streams.h"

// The input voltage of HW_ADC_FULL_SCALE: the reference voltage of the MCU
// (2.495 V) with the input dividers (41.964 and 4.1646)
#define FULL_SCALE_100V 104.70f
#define FULL_SCALE_10V 10.391f

typedef struct {
    float nplc;
    // the average: the sum of the last count blocks, the window is the count it
    // goes to
    uint32_t window;
    uint32_t count;
    int64_t sum;
    bool is_overflow;
    // the value until the first block after the inputs changed
    float held_value;
    // V = raw * scale + offset, with the calibration
    float scale;
    float offset;
    // its part of history
    int32_t *history;
} input_t;

static input_t inputs[NUM_AIN];
static int32_t line_frequency = AIN_LINE_FREQUENCY_DEFAULT;

// the inputs that are on, bit 0 - AIN1
static uint8_t enabled;
// AIN_FAST_OFF: no input has it
static ain_fast_t fast;
static uint8_t fast_ain;

// the inputs that are read, how many conversions per second there are, and how often
// each input is read
static uint8_t active;
static uint32_t conversion_rate;
static double readings_per_second;

// the first reading that is not in the averages yet
static uint32_t next_reading;

static const uint32_t fast_rates[AIN_NUM_FAST] = { 0, HW_ADC_FAST_RATE_1, HW_ADC_FAST_RATE_2 };

////////////////////////////////////////////////////////////////////////////////
// The averages. One input has too many readings to add them one by one to its average:
// they go to it in blocks of 80 us. With more inputs a block is one reading.

#define BLOCKS_PER_SECOND 12500U
_Static_assert(
    HW_ADC_SINGLE_RATE % BLOCKS_PER_SECOND == 0 && HW_ADC_FAST_RATE_1 % BLOCKS_PER_SECOND == 0 &&
    HW_ADC_FAST_RATE_2 % BLOCKS_PER_SECOND == 0 && HW_ADC_SCAN_RATE < BLOCKS_PER_SECOND,
    "BLOCKS_PER_SECOND");

// The sums of the blocks of the longest average, 25 periods of 50 Hz. The inputs that
// are read have an equal part each: with more of them each has fewer readings.
#define HISTORY_SIZE 6250U
_Static_assert(HISTORY_SIZE >= (uint32_t)AIN_NPLC_MAX * BLOCKS_PER_SECOND / 50, "HISTORY_SIZE");
_Static_assert(HISTORY_SIZE / NUM_AIN >= (uint32_t)AIN_NPLC_MAX * HW_ADC_SCAN_RATE / NUM_AIN / 50, "HISTORY_SIZE");
_Static_assert(HISTORY_SIZE / 2 >= (uint32_t)AIN_NPLC_MAX * HW_ADC_SCAN_RATE / 2 / 50, "HISTORY_SIZE");

static int32_t history[HISTORY_SIZE];
// readings in a block
static uint32_t block_size;
// of one input: the size, the place of the next block and the number of blocks
static uint32_t history_size;
static uint32_t history_next;
static uint32_t history_count;

static bool is_active(uint8_t ain) {
    return (active >> ain) & 1;
}

// the block n before the next one, 1 is the last one
static int32_t get_history(const input_t *input, uint32_t n) {
    return input->history[history_next >= n ? history_next - n : history_next + history_size - n];
}

// The average again from the blocks that are kept
static void restart_average(input_t *input) {
    input->count = input->window < history_count ? input->window : history_count;
    input->sum = 0;
    for (uint32_t n = 1; n <= input->count; n++) {
        input->sum += get_history(input, n);
    }
}

static void clear_history(void) {
    history_next = 0;
    history_count = 0;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        inputs[ain].count = 0;
        inputs[ain].sum = 0;
    }
}

static void add_block(input_t *input, int32_t block) {
    if (input->count == input->window) {
        input->sum -= get_history(input, input->window);
    } else {
        input->count++;
    }
    input->sum += block;
    input->history[history_next] = block;
}

// The next block of each input, false if its readings are not kept
static bool add_blocks(void) {
    int32_t sums[NUM_AIN];
    int32_t maxs[NUM_AIN];
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        if (is_active(ain) && !readings_get_sum(ain, next_reading, block_size, &sums[ain], &maxs[ain])) {
            return false;
        }
    }
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        if (is_active(ain)) {
            add_block(&inputs[ain], sums[ain]);
            inputs[ain].is_overflow = maxs[ain] >= HW_ADC_RAW_MAX;
        }
    }
    if (++history_next == history_size) {
        history_next = 0;
    }
    if (history_count < history_size) {
        history_count++;
    }
    return true;
}

void ain_tick(void) {
    uint32_t taken = readings_get_taken();
    while (taken - next_reading >= block_size) {
        if (!add_blocks()) {
            // the main loop stood still, the averages start again
            next_reading = taken - (taken - readings_get_oldest()) / 2;
            clear_history();
            break;
        }
        next_reading += block_size;
    }
}

static void update_window(input_t *input) {
    uint32_t window = (uint32_t)lround(input->nplc * readings_per_second / block_size / line_frequency);
    if (window < 1) {
        window = 1;
    }
    input->window = window < history_size ? window : history_size;
}

////////////////////////////////////////////////////////////////////////////////
// The inputs that are read

static uint8_t get_num_inputs(uint8_t mask) {
    uint8_t num = 0;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        num += (mask >> ain) & 1;
    }
    return num;
}

// The inputs new_active from the reading first on
static void set_inputs(uint8_t new_active, uint32_t new_rate, uint32_t first) {
    uint8_t changed = active ^ new_active;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        // NAN if it was not read
        inputs[ain].held_value = ain_get_value(ain);
    }

    uint8_t num_inputs = get_num_inputs(new_active);
    if (num_inputs == 0) {
        num_inputs = 1;
    }
    active = new_active;
    conversion_rate = new_rate;
    readings_per_second = (double)conversion_rate / num_inputs;
    block_size = conversion_rate > BLOCKS_PER_SECOND ? conversion_rate / BLOCKS_PER_SECOND : 1;
    next_reading = first;
    history_size = HISTORY_SIZE / num_inputs;
    clear_history();

    int32_t *next_history = history;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        input_t *input = &inputs[ain];
        update_window(input);
        if (is_active(ain)) {
            input->history = next_history;
            next_history += history_size;
        } else {
            input->is_overflow = false;
        }
        if ((changed >> ain) & 1) {
            if (is_active(ain)) {
                readings_set_transform(ain, input->offset, input->scale);
            } else {
                readings_clear_transform(ain);
            }
        }
    }
    readings_start(active, fast == AIN_FAST_OFF, HW_ADC_GET_RAW_SHIFT(conversion_rate));
}

// after enabled or fast changed
static void apply_inputs(void) {
    uint8_t new_active;
    uint32_t new_rate;
    if (fast != AIN_FAST_OFF) {
        new_active = 1 << fast_ain;
        new_rate = fast_rates[fast];
    } else {
        new_active = enabled;
        new_rate = get_num_inputs(enabled) > 1 ? HW_ADC_SCAN_RATE : HW_ADC_SINGLE_RATE;
    }
    if (new_active == active && new_rate == conversion_rate) {
        return;
    }

    uint32_t first = hw_adc_change_inputs_begin();
    set_inputs(new_active, new_rate, first);
    streams_change_rate(readings_per_second, first);
    hw_adc_change_inputs_end(active, conversion_rate);
}

void ain_set_enabled(uint8_t new_enabled) {
    enabled = new_enabled;
    if (!((enabled >> fast_ain) & 1)) {
        fast = AIN_FAST_OFF;
    }
    apply_inputs();
}

uint8_t ain_get_enabled(void) {
    return enabled;
}

void ain_set_fast(uint8_t ain, ain_fast_t new_fast) {
    if (new_fast != AIN_FAST_OFF) {
        fast = new_fast;
        fast_ain = ain;
        enabled |= 1 << ain;
    } else if (ain == fast_ain) {
        fast = AIN_FAST_OFF;
    }
    apply_inputs();
}

ain_fast_t ain_get_fast(uint8_t ain) {
    return ain == fast_ain ? fast : AIN_FAST_OFF;
}

uint8_t ain_get_active(void) {
    return active;
}

double ain_get_readings_per_second(void) {
    return readings_per_second;
}

////////////////////////////////////////////////////////////////////////////////

float ain_get_full_scale(uint8_t ain) {
    return ain < AIN_NUM_100V ? FULL_SCALE_100V : FULL_SCALE_10V;
}

float ain_get_value(uint8_t ain) {
    const input_t *input = &inputs[ain];
    if (!is_active(ain)) {
        return NAN;
    }
    if (input->count == 0) {
        return input->held_value;
    }
    return (float)((double)input->sum / (input->count * block_size)) * input->scale + input->offset;
}

bool ain_is_overflow(uint8_t ain) {
    return inputs[ain].is_overflow;
}

void ain_set_nplc(uint8_t ain, float nplc) {
    inputs[ain].nplc = nplc;
    update_window(&inputs[ain]);
    restart_average(&inputs[ain]);
}

float ain_get_nplc(uint8_t ain) {
    return inputs[ain].nplc;
}

bool ain_set_line_frequency(int32_t frequency) {
    if (frequency != 50 && frequency != 60) {
        return false;
    }
    line_frequency = frequency;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        ain_set_nplc(ain, inputs[ain].nplc);
    }
    return true;
}

int32_t ain_get_line_frequency(void) {
    return line_frequency;
}

void ain_update(uint8_t ain) {
    input_t *input = &inputs[ain];
    float cal_scale, cal_offset;
    cal_ain_linear(ain, &cal_scale, &cal_offset);
    input->scale = ain_get_full_scale(ain) / HW_ADC_FULL_SCALE * cal_scale;
    input->offset = cal_offset;
    if (is_active(ain)) {
        readings_set_transform(ain, input->offset, input->scale);
    }
}

void ain_init(void) {
    line_frequency = AIN_LINE_FREQUENCY_DEFAULT;
    enabled = AIN_ALL;
    fast = AIN_FAST_OFF;
    fast_ain = 0;
    active = 0;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        inputs[ain].nplc = AIN_NPLC_DEFAULT;
        inputs[ain].is_overflow = false;
        ain_update(ain);
    }
    set_inputs(AIN_ALL, HW_ADC_SCAN_RATE, 0);
}

void ain_start(void) {
    hw_adc_start(active, conversion_rate);
}

void ain_reset(void) {
    fast = AIN_FAST_OFF;
    ain_set_enabled(AIN_ALL);
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        ain_set_nplc(ain, AIN_NPLC_DEFAULT);
    }
}
