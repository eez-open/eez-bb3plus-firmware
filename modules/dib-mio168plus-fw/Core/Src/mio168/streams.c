#include "mio168.h"
#include "streams.h"

#include "module_fields.h"

#include <math.h>

// the channel of the readings with the DIN pins, after the analog inputs
#define READING_DIN AIN_NUM_CHANNELS

static const bb3_stream_def_t stream_defs[BB3_MAX_STREAMS] = {
    { MODULE_FIELD_AIN1, BB3_STREAMS_RAW, 0 },
    { MODULE_FIELD_AIN2, BB3_STREAMS_RAW, 1 },
    { MODULE_FIELD_AIN3, BB3_STREAMS_RAW, 2 },
    { MODULE_FIELD_AIN4, BB3_STREAMS_RAW, 3 },
    { MODULE_FIELD_DIN, BB3_STREAMS_BITS, READING_DIN },
};

////////////////////////////////////////////////////////////////////////////////
// The readings: the ADC readings and the DIN pins, the callbacks of the
// runtime (bb3_streams_callbacks_t)

// the readings taken while the range switches and settles are not valid
// (readings_invalidate_begin)
static bool get_raw(uint8_t channel, uint32_t seq, int32_t *raw) {
    if (channel == READING_DIN) {
        uint8_t din;
        if (!readings_get_din_at(seq, &din)) {
            return false;
        }
        *raw = din;
        return true;
    }
    return readings_get(channel, seq, raw);
}

////////////////////////////////////////////////////////////////////////////////
// ADC rate for the analog input streams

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

// AIN_READINGS_PER_SECOND (the best resolution) unless a stream asks for a
// period shorter than one reading at it, then 32 kSPS or
// AIN_MAX_READINGS_PER_SECOND, the one with the closer whole number of
// readings in the period (32 kSPS if the same).
static uint32_t get_needed_rate(float period) {
    if (!(period > 0) || period * AIN_READINGS_PER_SECOND >= MIN_READINGS) {
        return AIN_READINGS_PER_SECOND;
    }
    return period_error(period, RATE_32K) <= period_error(period, AIN_MAX_READINGS_PER_SECOND) ? RATE_32K : AIN_MAX_READINGS_PER_SECOND;
}

// above AIN_READINGS_PER_SECOND the ADC readings have 16 bits
static bb3_sample_format_t get_raw_format(uint32_t rate) {
    return rate > AIN_READINGS_PER_SECOND ? BB3_SAMPLE_FORMAT_INT16 : BB3_SAMPLE_FORMAT_INT24;
}

// After the FIELD_STREAM fields of a frame: switches the ADC rate to the one
// the analog input streams need (16, 32 or 64 kSPS).
static void streams_update_rate(float min_raw_period) {
    uint32_t rate = get_needed_rate(min_raw_period);
    if (rate == readings_get_rate()) {
        return;
    }

    uint32_t seq;
    if (!adc_rate_switch_begin(rate, &seq)) {
        return;
    }
    readings_on_rate_change(rate, seq);
    bb3_streams_change_rate(readings_get_readings_per_second(), seq);
    bb3_streams_set_raw_format(get_raw_format(rate));
    adc_rate_switch_end();

    // the windows before the change, at the old rate, before another change
    // can come (e.g. from the other link in the same main loop pass)
    readings_tick();
}

////////////////////////////////////////////////////////////////////////////////

static const bb3_streams_callbacks_t callbacks = {
    .get_write_seq = readings_get_write_seq,
    .get_oldest_seq = readings_get_oldest_seq,
    .get_raw = get_raw,
    .get_transform = ain_get_transform,
    .on_streams_changed = streams_update_rate,
};

void streams_init(void) {
    bb3_streams_init(stream_defs, BB3_MAX_STREAMS, &callbacks, AIN_READINGS_PER_SECOND, BB3_SAMPLE_FORMAT_INT24);
}

void streams_set_readings_per_second(double readings_per_second) {
    bb3_streams_set_readings_per_second(readings_per_second);
}
