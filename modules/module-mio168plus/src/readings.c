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

#include "module.h"
#include "hw.h"
#include "afe3/ain.h"
#include "readings.h"

#include <math.h>
#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// The ADC readings (put by the ADC interrupt) and the DIN state of each window
// (1 ms of readings), the field sample streams make their samples from them
// (streams.c). The main loop averages each window into one AIN sample
// (ain_on_samples: AIN values, auto range, AC analysis).
//
// The ADC rate can change (readings_on_rate_change): the windows at a rate
// start at its first reading, the last window at the previous rate can be
// shorter, the windows are numbered on.

// 64 ms at 16 kSPS (16 ms at 64 kSPS), power of two (the simulator keeps more,
// its main loop is the frame exchange with BB3+)
#ifdef READINGS_RING_SIZE
#define RING_SIZE READINGS_RING_SIZE
#else
#define RING_SIZE 1024
#endif
_Static_assert((RING_SIZE & (RING_SIZE - 1)) == 0, "RING_SIZE must be a power of 2");
// the oldest readings are not read, they could be overwritten while read
#define READ_MARGIN 32

#define DIN_RING_SIZE 64

// a reading that couldn't be read, the ADC (24-bit) never gives it
#define INVALID_READING INT32_MIN

// The real reading rate (the ADC clock is its internal oscillator) is
// measured against the system tick (crystal) since the first reading after the
// ADC start (it comes about 70 ms after the START command) or after a rate
// change, the longer the more accurate (the tick is 1 ms): the streams get it
// every RATE_INTERVAL_MS, until the first result of this length every
// RATE_FIRST_INTERVAL_MS. After RATE_MAX_MS the measurement continues from a
// point RATE_MAX_MS / 2 later (the reading numbers wrap after 74 hours).
#define RATE_FIRST_INTERVAL_MS 2000U
#define RATE_INTERVAL_MS 10000U
#define RATE_MAX_MS (2U * 3600U * 1000U)

typedef struct {
    uint32_t tick;
    uint32_t seq;
} rate_point_t;

static int32_t ring[RING_SIZE][AIN_NUM_CHANNELS];
// the readings below it are final
static volatile uint32_t write_seq;

// Range switches (readings_invalidate_begin): a bit for each channel whose new
// readings are stored as not valid, until invalid_end[channel] if its bit is
// set in invalid_ended (the range settles), else until the switch ends. The
// main loop changes them, the ADC interrupt (readings_set) only reads them.
static volatile uint8_t invalid_channels;
static volatile uint8_t invalid_ended;
static volatile uint32_t invalid_end[AIN_NUM_CHANNELS];

static struct {
    uint32_t window;
    uint8_t din;
} din_ring[DIN_RING_SIZE];
static uint8_t din_state;

static uint32_t processed_seq;

static volatile bool rate_restart;
// waits for the first reading after rate_wait_seq
static bool rate_wait;
static uint32_t rate_wait_seq;
static rate_point_t rate_start;
static rate_point_t rate_next;
static bool rate_next_set;
static uint32_t rate_update_tick;

// Windows at a rate: the readings in a window, the first reading of the
// windows and the number of its window.
typedef struct {
    uint32_t window_readings;
    uint32_t origin;
    uint32_t base;
} windows_t;

// the nominal rate and the windows of the readings taken now (the ADC
// interrupt)
static uint32_t rate = AIN_READINGS_PER_SECOND;
static windows_t windows = { AIN_READINGS_PER_SECOND / AIN_SAMPLE_RATE, 0, 0 };

// after a rate change: the windows of the readings below old_end, at the old
// rate, not processed yet
static bool old_pending;
static windows_t old_windows;
static uint32_t old_end;

// The origin of windows / old_windows is newer than the oldest reading kept:
// only then a reading is compared with it (readings_get_din_at). readings_tick
// clears them, long before the reading numbers wrap around.
static bool origin_kept;
static bool old_origin_kept;

// measured / nominal rate, the error of the ADC clock (the same at all the
// rates), and how long it was measured, at most RATE_INTERVAL_MS counts
static double rate_ratio = 1.0;
static uint32_t rate_ratio_ms;

void readings_init(void) {
    for (uint32_t i = 0; i < RING_SIZE; i++) {
        for (uint8_t ch = 0; ch < AIN_NUM_CHANNELS; ch++) {
            ring[i][ch] = INVALID_READING;
        }
    }
    for (uint32_t i = 0; i < DIN_RING_SIZE; i++) {
        din_ring[i].window = UINT32_MAX;
    }
    write_seq = 0;
    invalid_channels = 0;
    invalid_ended = 0;
    processed_seq = 0;
    rate_restart = true;
    rate = AIN_READINGS_PER_SECOND;
    windows.window_readings = AIN_READINGS_PER_SECOND / AIN_SAMPLE_RATE;
    windows.origin = 0;
    windows.base = 0;
    old_pending = false;
    origin_kept = false;
    old_origin_kept = false;
    rate_ratio = 1.0;
    rate_ratio_ms = 0;
}

void readings_on_adc_start(void) {
    rate_restart = true;
}

// the new reading seq of the channel with the invalid_channels bit is taken
// while its range switches or settles
static bool is_switching(uint8_t channel, uint32_t seq) {
    return !(invalid_ended & (1U << channel)) || (int32_t)(seq - invalid_end[channel]) < 0;
}

void readings_set(uint32_t seq, const int32_t raw[AIN_NUM_CHANNELS], bool valid) {
    int32_t *reading = ring[seq % RING_SIZE];
    if (!valid) {
        for (uint8_t ch = 0; ch < AIN_NUM_CHANNELS; ch++) {
            reading[ch] = INVALID_READING;
        }
        return;
    }
    uint8_t invalid = invalid_channels;
    if (!invalid) {
        memcpy(reading, raw, sizeof(ring[0]));
        return;
    }
    for (uint8_t ch = 0; ch < AIN_NUM_CHANNELS; ch++) {
        reading[ch] = (invalid & (1U << ch)) && is_switching(ch, seq) ? INVALID_READING : raw[ch];
    }
}

void readings_publish(uint32_t seq) {
    // the readings are stored before they are published
    MEMORY_BARRIER();
    if ((int32_t)(seq - write_seq) > 0) {
        write_seq = seq;
    }
}

uint32_t readings_get_nominal_rate(void) {
    return rate;
}

uint32_t readings_get_window_readings(void) {
    return windows.window_readings;
}

static uint32_t window_number(const windows_t *w, uint32_t seq) {
    return w->base + (seq - w->origin) / w->window_readings;
}

bool readings_is_window_end(uint32_t seq) {
    return ((seq + 1 - windows.origin) & (windows.window_readings - 1)) == 0;
}

uint32_t readings_get_window(uint32_t seq) {
    return window_number(&windows, seq);
}

void readings_set_din(uint32_t window, uint8_t din) {
    din_ring[window % DIN_RING_SIZE].din = din;
    din_ring[window % DIN_RING_SIZE].window = window;
    din_state = din;
}

uint32_t readings_taken(void) {
    return write_seq;
}

uint32_t readings_oldest(void) {
    return write_seq - (RING_SIZE - READ_MARGIN);
}

uint32_t readings_get_processed_seq(void) {
    return processed_seq;
}

bool readings_get(uint8_t channel, uint32_t seq, int32_t *raw) {
    uint32_t seq_now = write_seq;
    MEMORY_BARRIER();
    if (channel >= AIN_NUM_CHANNELS || seq_now - seq - 1 >= RING_SIZE - READ_MARGIN) {
        return false;
    }
    int32_t value = ring[seq % RING_SIZE][channel];
    if (value == INVALID_READING) {
        return false;
    }
    *raw = value;
    return true;
}

// The bits are set before write_seq is read: a reading the ADC interrupt
// stored before is below it (the interrupt publishes it), so it is overwritten
// here, the interrupt stores the later ones as not valid.
void readings_invalidate_begin(uint8_t channel, uint32_t seq) {
    uint8_t bit = 1U << channel;
    invalid_ended &= ~bit;
    MEMORY_BARRIER();
    invalid_channels |= bit;
    MEMORY_BARRIER();

    uint32_t end = write_seq;
    uint32_t oldest = end - (RING_SIZE - READ_MARGIN);
    if ((int32_t)(seq - oldest) < 0) {
        seq = oldest;
    }
    for (; (int32_t)(end - seq) > 0; seq++) {
        ring[seq % RING_SIZE][channel] = INVALID_READING;
    }
}

void readings_invalidate_end(uint8_t channel, uint32_t count) {
    invalid_end[channel] = write_seq + count;
    MEMORY_BARRIER();
    invalid_ended |= 1U << channel;
}

// The channels whose readings are all taken after the range settled: their
// bits are cleared long before the reading numbers wrap (is_switching).
static void end_invalid(uint32_t seq) {
    uint8_t ended = invalid_channels & invalid_ended;
    for (uint8_t ch = 0; ch < AIN_NUM_CHANNELS; ch++) {
        if ((ended & (1U << ch)) && (int32_t)(seq - invalid_end[ch]) >= 0) {
            invalid_channels &= ~(1U << ch);
        }
    }
}

uint8_t readings_get_din(void) {
    return din_state;
}

// Returns true if the reading seq, one taken, is at or after the origin of the
// windows w: by the readings taken since them (now is write_seq), and only if
// the origin is newer than the oldest reading kept (w_origin_kept), otherwise
// every reading kept is after it.
static bool is_after_origin(const windows_t *w, bool w_origin_kept, uint32_t now, uint32_t seq) {
    return !w_origin_kept || now - seq <= now - w->origin;
}

bool readings_get_din_at(uint32_t seq, uint8_t *din) {
    // the window that ends at or before the reading, by the windows of the
    // reading after it
    uint32_t now = write_seq;
    const windows_t *w;
    if (is_after_origin(&windows, origin_kept, now, seq + 1)) {
        w = &windows;
    } else if (is_after_origin(&old_windows, old_origin_kept, now, seq + 1)) {
        w = &old_windows;
    } else {
        return false;
    }
    uint32_t window = window_number(w, seq + 1) - 1;

    if (din_ring[window % DIN_RING_SIZE].window == window) {
        *din = din_ring[window % DIN_RING_SIZE].din;
        return true;
    }

    // not read (e.g. at AIN_MAX_READINGS_PER_SECOND): the newest older one,
    // found once for all the readings of the window
    static uint32_t held_window = UINT32_MAX;
    static uint8_t held_din;
    if (window == held_window) {
        *din = held_din;
        return true;
    }
    // An entry can be of any age: compared by the windows since it. A newer
    // one is at most the windows of the ring after it.
    bool found = false;
    uint32_t newest_age = 0;
    for (uint32_t i = 0; i < DIN_RING_SIZE; i++) {
        uint32_t entry = din_ring[i].window;
        if (entry == UINT32_MAX || entry - window - 1 < DIN_RING_SIZE) {
            continue;
        }
        uint32_t age = window - entry;
        if (!found || age < newest_age) {
            newest_age = age;
            *din = din_ring[i].din;
            found = true;
        }
    }
    if (found) {
        held_window = window;
        held_din = *din;
    }
    return found;
}

static void measure_rate(uint32_t seq) {
    uint32_t now = hw_tick_ms();
    if (rate_restart) {
        rate_restart = false;
        rate_wait = true;
        rate_wait_seq = seq;
    }

    if (rate_wait) {
        if (seq == rate_wait_seq) {
            return;
        }
        rate_wait = false;
        rate_start.tick = now;
        rate_start.seq = seq;
        rate_next_set = false;
        rate_update_tick = now;
        return;
    }

    if (now - rate_update_tick < (rate_ratio_ms < RATE_INTERVAL_MS ? RATE_FIRST_INTERVAL_MS : RATE_INTERVAL_MS)) {
        return;
    }
    rate_update_tick = now;

    uint32_t elapsed = now - rate_start.tick;
    double measured = (double)(seq - rate_start.seq) * 1000.0 / elapsed;
    // not a less accurate one than before the rate change
    if (elapsed >= rate_ratio_ms && measured > 0.9 * rate && measured < 1.1 * rate) {
        rate_ratio = measured / rate;
        rate_ratio_ms = elapsed < RATE_INTERVAL_MS ? elapsed : RATE_INTERVAL_MS;
        bb3_streams_set_measured_rate(measured);
    }

    if (!rate_next_set && now - rate_start.tick >= RATE_MAX_MS / 2) {
        rate_next.tick = now;
        rate_next.seq = seq;
        rate_next_set = true;
    } else if (rate_next_set && now - rate_start.tick >= RATE_MAX_MS) {
        rate_start = rate_next;
        rate_next_set = false;
    }
}

// The window of the count readings from first.
static void process_window(uint32_t first, uint32_t count, bool lost) {
    int32_t raw[AIN_NUM_CHANNELS];
    bool valid[AIN_NUM_CHANNELS];
    for (uint8_t ch = 0; ch < AIN_NUM_CHANNELS; ch++) {
        int64_t sum = 0;
        uint32_t n = 0;
        for (uint32_t i = 0; i < count && !lost; i++) {
            int32_t value = ring[(first + i) % RING_SIZE][ch];
            if (value != INVALID_READING) {
                sum += value;
                n++;
            }
        }
        valid[ch] = n > 0;
        raw[ch] = n > 0 ? (int32_t)((sum >= 0 ? sum + n / 2 : sum - n / 2) / (int64_t)n) : 0;
    }

    ain_on_samples(raw, valid);
}

// The complete windows of the readings below end.
static void process_windows(const windows_t *w, uint32_t end) {
    uint32_t n = w->window_readings;

    // the readings the main loop came too late for, the windows (whole ones)
    // are given without values
    if (end - processed_seq > RING_SIZE - READ_MARGIN) {
        uint32_t oldest = end - (RING_SIZE - READ_MARGIN);
        while ((int32_t)(oldest - processed_seq) > 0 && end - processed_seq >= n) {
            process_window(processed_seq, n, true);
            processed_seq += n;
        }
    }

    while (end - processed_seq >= n) {
        process_window(processed_seq, n, false);
        processed_seq += n;
    }
}

void readings_tick(void) {
    uint32_t seq = write_seq;
    MEMORY_BARRIER();

    if (old_pending) {
        // the windows before the rate change, the last one can be shorter
        process_windows(&old_windows, old_end);
        if (processed_seq != old_end) {
            process_window(processed_seq, old_end - processed_seq, false);
            processed_seq = old_end;
        }
        old_pending = false;
    }

    process_windows(&windows, seq);

    // the origins no reading kept is before
    if (seq - windows.origin > RING_SIZE - READ_MARGIN) {
        origin_kept = false;
        old_origin_kept = false;
    } else if (seq - old_windows.origin > RING_SIZE - READ_MARGIN) {
        old_origin_kept = false;
    }

    end_invalid(seq);
    measure_rate(seq);
}

void readings_on_rate_change(uint32_t new_rate, uint32_t seq) {
    // the windows below seq at the old rate are processed by readings_tick
    // (not here: the auto range switches the range from the windows)
    old_windows = windows;
    old_origin_kept = origin_kept;
    old_end = seq;
    old_pending = true;
    origin_kept = true;

    // numbered on after the last window at the old rate
    uint32_t n = windows.window_readings;
    windows.base = window_number(&windows, seq) + ((seq - windows.origin) % n != 0 ? 1 : 0);
    windows.origin = seq;
    windows.window_readings = new_rate / AIN_SAMPLE_RATE;
    rate = new_rate;

    // the measurement starts again, the error of the ADC clock stays (the
    // streams get the rate from readings_get_measured_rate)
    rate_restart = true;
}

double readings_get_measured_rate(void) {
    return rate * rate_ratio;
}
