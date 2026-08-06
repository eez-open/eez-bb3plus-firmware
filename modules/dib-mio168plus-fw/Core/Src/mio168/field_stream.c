#include "mio168.h"
#include "field_stream.h"

#include "assets.h"

#include <math.h>

#define STREAM_AIN1 0 // AIN1 .. AIN4
#define STREAM_DIN 4

static const bb3p_fs_stream_def_t stream_defs[BB3P_FS_MAX_STREAMS] = {
    { BB3P_CUSTOM_FIELD_TAG_AIN1 - BB3P_CUSTOM_FIELD_TAG_START, BB3P_FS_RAW, 0 },
    { BB3P_CUSTOM_FIELD_TAG_AIN2 - BB3P_CUSTOM_FIELD_TAG_START, BB3P_FS_RAW, 1 },
    { BB3P_CUSTOM_FIELD_TAG_AIN3 - BB3P_CUSTOM_FIELD_TAG_START, BB3P_FS_RAW, 2 },
    { BB3P_CUSTOM_FIELD_TAG_AIN4 - BB3P_CUSTOM_FIELD_TAG_START, BB3P_FS_RAW, 3 },
    { BB3P_CUSTOM_FIELD_TAG_DIN - BB3P_CUSTOM_FIELD_TAG_START, BB3P_FS_BITS, 0 },
};

// the readings taken while the range switches and settles are not valid
static bool get_raw(uint8_t channel, uint32_t seq, int32_t *raw) {
    return readings_get(channel, seq, raw) && ain_is_reading_valid(channel, seq);
}

static const bb3p_fs_raw_t raw_readings = {
    readings_get_write_seq,
    readings_get_oldest_seq,
    get_raw,
    ain_get_transform,
    ain_raw_to_value,
    BB3P_SAMPLE_FORMAT_INT24
};

void fs_init(void) {
    bb3p_fs_init(stream_defs, BB3P_FS_MAX_STREAMS, &raw_readings, AIN_READINGS_PER_SECOND, AIN_READINGS_PER_SECOND / AIN_SAMPLE_RATE);
}

void fs_set_readings_per_second(double readings_per_second) {
    bb3p_fs_set_readings_per_second(readings_per_second);
}

void fs_on_window(const float *ain, uint8_t din, uint32_t num_readings, uint32_t end_seq) {
    for (uint8_t i = 0; i < AIN_NUM_CHANNELS; i++) {
        bb3p_fs_push_window(STREAM_AIN1 + i, ain[i], num_readings, end_seq);
    }
    bb3p_fs_push_bits(STREAM_DIN, din, num_readings, end_seq);
}

////////////////////////////////////////////////////////////////////////////////
// ADC rate for the raw streams

#define RATE_32K 32000

// a period at least this many readings at AIN_READINGS_PER_SECOND doesn't need
// a faster rate
#define MIN_READINGS 0.99f

// relative error of the period in the readings at the rate
static float period_error(float period, uint32_t rate) {
    float readings = floorf(period * rate + 0.5f);
    if (readings < 1) {
        readings = 1;
    }
    return fabsf(readings / rate - period) / period;
}

// AIN_READINGS_PER_SECOND (the best resolution) unless a raw stream asks for
// a period shorter than one reading at it, then 32 kSPS or
// AIN_MAX_READINGS_PER_SECOND, the one with the closer whole number of
// readings in the period (32 kSPS if the same). At most 32 kSPS while the
// function generator runs: its SPI4 writes don't fit between the readings at
// AIN_MAX_READINGS_PER_SECOND.
static uint32_t get_needed_rate(void) {
    float period = bb3p_fs_get_min_raw_period();
    if (!(period > 0) || period * AIN_READINGS_PER_SECOND >= MIN_READINGS) {
        return AIN_READINGS_PER_SECOND;
    }
    if (funcgen_is_active()) {
        return RATE_32K;
    }
    return period_error(period, RATE_32K) <= period_error(period, AIN_MAX_READINGS_PER_SECOND) ? RATE_32K : AIN_MAX_READINGS_PER_SECOND;
}

void fs_update_rate(void) {
    uint32_t rate = get_needed_rate();
    if (rate == readings_get_rate()) {
        return;
    }

    uint32_t seq;
    if (!adc_rate_switch_begin(rate, &seq)) {
        return;
    }
    readings_on_rate_change(rate, seq);
    adc_rate_switch_end();

    // the windows before the change, then the streams (fs_on_rate_change)
    readings_tick();
}

void fs_on_rate_change(uint32_t rate, uint32_t seq) {
    bb3p_fs_change_rate(readings_get_readings_per_second(), readings_get_window_readings(), seq);
    // above AIN_READINGS_PER_SECOND the ADC readings have 16 bits
    bb3p_fs_set_one_reading_format(rate > AIN_READINGS_PER_SECOND ? BB3P_SAMPLE_FORMAT_INT16 : BB3P_SAMPLE_FORMAT_INT24);
}

#include "../../../../eez-bb3plus-cm5-firmware/bb3-plus-dib-interface/bb3p-field-stream.c"
