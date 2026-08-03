#include "mio168.h"
#include "field_stream.h"

#include <math.h>
#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// The ADC readings (AIN_READINGS_PER_SECOND, put by the ADC interrupt) and the
// DIN state of each window (AIN_WINDOW_READINGS readings, 1 ms): the time base
// of the field sample streams. The main loop averages each window into one AIN
// sample (ain_on_samples: AIN values, auto range, AC analysis) and gives the
// windows to the field sample streams, which make the samples above 1 kSPS
// from the readings.

// 64 ms at 16 kSPS, power of two (the simulator keeps more, its main loop is
// the frame exchange with BB3+)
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
// measured against the system tick (crystal) since the ADC started, the longer
// the more accurate (the tick is 1 ms): the streams get it every
// RATE_INTERVAL_MS. After RATE_MAX_MS the measurement continues from a point
// RATE_MAX_MS / 2 later (the reading numbers wrap after 74 hours).
#define RATE_INTERVAL_MS 10000
#define RATE_MAX_MS (2U * 3600U * 1000U)

typedef struct {
    uint32_t tick;
    uint32_t seq;
} rate_point_t;

static int32_t ring[RING_SIZE][AIN_NUM_CHANNELS];
// the readings below it are final
static volatile uint32_t write_seq;

static struct {
    uint32_t window;
    uint8_t din;
} din_ring[DIN_RING_SIZE];
static uint8_t din_state;

static uint32_t processed_seq;
static uint8_t processed_din;

static volatile bool rate_restart;
static rate_point_t rate_start;
static rate_point_t rate_next;
static bool rate_next_set;
static uint32_t rate_update_tick;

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
    processed_seq = 0;
    rate_restart = true;
}

void readings_on_adc_start(void) {
    rate_restart = true;
}

void readings_set(uint32_t seq, const int32_t raw[AIN_NUM_CHANNELS], bool valid) {
    for (uint8_t ch = 0; ch < AIN_NUM_CHANNELS; ch++) {
        ring[seq % RING_SIZE][ch] = valid ? raw[ch] : INVALID_READING;
    }
}

void readings_publish(uint32_t seq) {
    // the readings are stored before they are published
    __DMB();
    if ((int32_t)(seq - write_seq) > 0) {
        write_seq = seq;
    }
}

void readings_set_din(uint32_t window, uint8_t din) {
    din_ring[window % DIN_RING_SIZE].din = din;
    din_ring[window % DIN_RING_SIZE].window = window;
    din_state = din;
}

uint32_t readings_get_write_seq(void) {
    return write_seq;
}

uint32_t readings_get_oldest_seq(void) {
    return write_seq - (RING_SIZE - READ_MARGIN);
}

uint32_t readings_get_processed_seq(void) {
    return processed_seq;
}

bool readings_get(uint8_t channel, uint32_t seq, int32_t *raw) {
    uint32_t seq_now = write_seq;
    __DMB();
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

uint8_t readings_get_din(void) {
    return din_state;
}

static void measure_rate(uint32_t seq) {
    uint32_t now = HAL_GetTick();
    if (rate_restart) {
        rate_restart = false;
        rate_start.tick = now;
        rate_start.seq = seq;
        rate_next_set = false;
        rate_update_tick = now;
        return;
    }

    if (now - rate_update_tick < RATE_INTERVAL_MS) {
        return;
    }
    rate_update_tick = now;

    double rate = (double)(seq - rate_start.seq) * 1000.0 / (now - rate_start.tick);
    if (rate > 0.9 * AIN_READINGS_PER_SECOND && rate < 1.1 * AIN_READINGS_PER_SECOND) {
        fs_set_readings_per_second(rate);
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

// The window of the readings first .. first + AIN_WINDOW_READINGS - 1.
static void process_window(uint32_t first, bool lost) {
    int32_t raw[AIN_NUM_CHANNELS];
    bool valid[AIN_NUM_CHANNELS];
    for (uint8_t ch = 0; ch < AIN_NUM_CHANNELS; ch++) {
        int64_t sum = 0;
        uint32_t count = 0;
        for (uint32_t i = 0; i < AIN_WINDOW_READINGS && !lost; i++) {
            int32_t value = ring[(first + i) % RING_SIZE][ch];
            if (value != INVALID_READING && ain_is_reading_valid(ch, first + i)) {
                sum += value;
                count++;
            }
        }
        valid[ch] = count > 0;
        raw[ch] = count > 0 ? (int32_t)((sum >= 0 ? sum + count / 2 : sum - count / 2) / (int64_t)count) : 0;
    }

    float instant[AIN_NUM_CHANNELS];
    ain_on_samples(raw, valid, instant);

    // the DIN state at the end of the window, the last one if not read
    uint32_t window = first / AIN_WINDOW_READINGS;
    if (din_ring[window % DIN_RING_SIZE].window == window) {
        processed_din = din_ring[window % DIN_RING_SIZE].din;
    }

    fs_on_window(instant, processed_din, first + AIN_WINDOW_READINGS);
}

void readings_tick(void) {
    uint32_t seq = write_seq;
    __DMB();

    // the readings the main loop came too late for, the windows (whole ones,
    // the time base of the streams) are given without values
    if (seq - processed_seq > RING_SIZE - READ_MARGIN) {
        uint32_t oldest = seq - (RING_SIZE - READ_MARGIN);
        while ((int32_t)(oldest - processed_seq) > 0) {
            process_window(processed_seq, true);
            processed_seq += AIN_WINDOW_READINGS;
        }
    }

    while (seq - processed_seq >= AIN_WINDOW_READINGS) {
        process_window(processed_seq, false);
        processed_seq += AIN_WINDOW_READINGS;
    }

    measure_rate(seq);
}
