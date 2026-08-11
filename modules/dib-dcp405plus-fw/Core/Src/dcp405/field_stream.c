#include "field_stream.h"

#include "assets.h"
#include "channel.h"

#include <math.h>

#define STREAM_U 0
#define STREAM_I 1
#define STREAM_P 2

static const bb3p_fs_stream_def_t stream_defs[BB3P_FS_MAX_STREAMS] = {
    { BB3P_CUSTOM_FIELD_TAG_CH_U_MON - BB3P_CUSTOM_FIELD_TAG_START, BB3P_FS_RAW, CH_RESOURCE_U },
    { BB3P_CUSTOM_FIELD_TAG_CH_I_MON - BB3P_CUSTOM_FIELD_TAG_START, BB3P_FS_RAW, CH_RESOURCE_I },
    { BB3P_CUSTOM_FIELD_TAG_CH_P_MON - BB3P_CUSTOM_FIELD_TAG_START, BB3P_FS_WINDOWS, 0 },
};

static bool get_raw(uint8_t channel, uint32_t seq, int32_t *raw) {
    int32_t u_raw, i_raw;
    if (!hw_get_mon_reading(seq, &u_raw, &i_raw)) {
        return false;
    }
    *raw = channel == CH_RESOURCE_U ? u_raw : i_raw;
    return true;
}

static float raw_to_value(uint8_t channel, uint32_t seq, int32_t raw) {
    return ch_mon_raw_to_value(channel, seq, (float)raw);
}

static const bb3p_fs_raw_t raw_readings = {
    hw_mon_write_seq,
    hw_mon_oldest_seq,
    get_raw,
    ch_get_mon_transform,
    raw_to_value,
    BB3P_SAMPLE_FORMAT_INT24 // see set_one_reading_format
};

////////////////////////////////////////////////////////////////////////////////
// ADC rate for the raw streams

// The ADC rates, CH_MON_F_MOD / OSR, from CH_MON_SAMPLE_RATE_DEFAULT up. The
// lower the rate, the better the resolution (ADS131A04 datasheet SBAS590E,
// table 1, gain 1: 21.4 effective bits at 1 kSPS, 19.4 at 16 kSPS, 18.8 at
// 32 kSPS, 17.7 at 64 kSPS, 15.6 at 128 kSPS), also of a sample averaged from
// more readings (e.g. 16 kSPS is better than 2 readings at 32 kSPS).
static const uint16_t osr_values[] = { 4096, 2048, 1024, 800, 768, 512, 400, 384, 256, 200, 192, 128, 96, 64, 48, 32 };
_Static_assert(CH_MON_SAMPLE_RATE_DEFAULT == CH_MON_F_MOD / 4096, "osr_values start at CH_MON_SAMPLE_RATE_DEFAULT");

#define NUM_RATES (sizeof(osr_values) / sizeof(osr_values[0]))

// a period at least this many readings at a rate can be made from them
#define MIN_READINGS 0.99

// relative period error a slower rate can have above the smallest one
#define PERIOD_ERROR_TOLERANCE 0.01

// the readings at the rates above it have 16 effective bits at most
#define MAX_INT24_RATE 85333U

// exact readings per second of the rate (CH_MON_F_MOD / OSR rounded down)
static double get_readings_per_second(uint32_t rate) {
    for (uint32_t i = 0; i < NUM_RATES; i++) {
        if (CH_MON_F_MOD / osr_values[i] == rate) {
            return (double)CH_MON_F_MOD / osr_values[i];
        }
    }
    return rate;
}

static uint32_t get_window_readings(double readings_per_second) {
    return (uint32_t)(readings_per_second * FS_MIN_PERIOD_MS / 1000);
}

// relative error of the period in the whole readings at the rate
static double get_period_error(double period, double readings_per_second) {
    double readings = floor(period * readings_per_second + 0.5);
    if (readings < 1) {
        readings = 1;
    }
    return fabs(readings / readings_per_second - period) / period;
}

// CH_MON_SAMPLE_RATE_DEFAULT unless a raw stream asks for a period it
// can't make well. Then of the rates with at least one reading in the period
// the slowest one with the period error at most PERIOD_ERROR_TOLERANCE above
// the smallest one, e.g. 10240 SPS for 10 kSPS (1 reading, 2.3 % error,
// 128 kSPS has 1.6 %).
static uint32_t get_needed_rate(void) {
    double period = bb3p_fs_get_min_raw_period();
    if (!(period > 0)) {
        return CH_MON_SAMPLE_RATE_DEFAULT;
    }

    double errors[NUM_RATES];
    double min_error = INFINITY;
    for (uint32_t i = 0; i < NUM_RATES; i++) {
        double readings_per_second = (double)CH_MON_F_MOD / osr_values[i];
        errors[i] = period * readings_per_second >= MIN_READINGS ? get_period_error(period, readings_per_second) : INFINITY;
        if (errors[i] < min_error) {
            min_error = errors[i];
        }
    }

    uint32_t i = 0;
    if (min_error < INFINITY) {
        while (errors[i] > min_error + PERIOD_ERROR_TOLERANCE) {
            i++;
        }
    } else {
        // shorter than one reading at the fastest rate
        i = NUM_RATES - 1;
    }
    return CH_MON_F_MOD / osr_values[i];
}

static void set_one_reading_format(uint32_t rate) {
    bb3p_fs_set_one_reading_format(rate > MAX_INT24_RATE ? BB3P_SAMPLE_FORMAT_INT16 : BB3P_SAMPLE_FORMAT_INT24);
}

void fs_update_rate(void) {
    uint32_t rate = get_needed_rate();
    if (rate == hw_mon_sample_rate()) {
        return;
    }

    uint32_t seq;
    if (hw_mon_rate_switch_begin(rate, &seq)) {
        // the window of the readings at the old rate first
        ch_measure_now();
        double readings_per_second = get_readings_per_second(rate);
        bb3p_fs_change_rate(readings_per_second, get_window_readings(readings_per_second), seq);
        set_one_reading_format(rate);
    }
    hw_mon_rate_switch_end();
}

////////////////////////////////////////////////////////////////////////////////

void fs_init(void) {
    uint32_t rate = hw_mon_sample_rate();
    double readings_per_second = get_readings_per_second(rate);
    bb3p_fs_init(stream_defs, BB3P_FS_MAX_STREAMS, &raw_readings, readings_per_second, get_window_readings(readings_per_second));
    set_one_reading_format(rate);
}

void fs_on_measurement(float u, float i, uint32_t num_readings, uint32_t end_seq) {
    bb3p_fs_push_window(STREAM_U, u, num_readings, end_seq);
    bb3p_fs_push_window(STREAM_I, i, num_readings, end_seq);
    bb3p_fs_push_window(STREAM_P, u * i, num_readings, end_seq);
}

#include "../../../../eez-bb3plus-cm5-firmware/bb3-plus-dib-interface/bb3p-field-stream.c"
