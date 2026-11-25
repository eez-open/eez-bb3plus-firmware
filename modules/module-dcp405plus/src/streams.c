#include "streams.h"

#include "channel.h"
#include "hw.h"
#include "module_fields.h"

#include <math.h>

static bb3_stream_state_t stream_states[DCP405_NUM_STREAMS];

static const bb3_stream_def_t stream_defs[DCP405_NUM_STREAMS] = {
    { MODULE_FIELD_U(MODULE_U_MON), BB3_STREAM_KIND_RAW, CH_RESOURCE_U },
    { MODULE_FIELD_I(MODULE_I_MON), BB3_STREAM_KIND_RAW, CH_RESOURCE_I },
};

////////////////////////////////////////////////////////////////////////////////
// The readings of the ADC, the callbacks of the runtime
// (bb3_streams_callbacks_t)

static bool get_raw(uint8_t source, uint32_t reading, int32_t *raw) {
    int32_t u_raw, i_raw;
    if (!hw_get_mon_reading(reading, &u_raw, &i_raw)) {
        return false;
    }
    *raw = source == CH_RESOURCE_U ? u_raw : i_raw;
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// ADC rate for the streams

// The ADC rates (ch_mon_rate), from CH_MON_READING_RATE_DEFAULT up. The lower
// the rate, the better the resolution (ADS131A04 datasheet SBAS590E, table 1,
// gain 1: 21.4 effective bits at 1 kSPS, 19.4 at 16 kSPS, 18.8 at 32 kSPS,
// 17.7 at 64 kSPS, 15.6 at 128 kSPS), also of the average of more readings
// BB3+ makes (e.g. 16 kSPS is better than 2 readings at 32 kSPS).

// a period at least this many readings at a rate can be made from them
#define MIN_READINGS 0.99

// relative period error a slower rate can have above the smallest one
#define PERIOD_ERROR_TOLERANCE 0.01

// the readings at the rates above it have 16 effective bits at most
#define MAX_INT24_RATE 85333U

// relative error of the period in the whole readings at the rate
static double get_period_error(double period, double readings_per_second) {
    double readings = floor(period * readings_per_second + 0.5);
    if (readings < 1) {
        readings = 1;
    }
    return fabs(readings / readings_per_second - period) / period;
}

// CH_MON_READING_RATE_DEFAULT unless a stream asks for a period it can't make
// well. Then of the rates with at least one reading in the period
// the slowest one with the period error at most PERIOD_ERROR_TOLERANCE above
// the smallest one, e.g. 10240 SPS for 10 kSPS (1 reading, 2.3 % error,
// 128 kSPS has 1.6 %).
static uint32_t get_needed_rate(double period) {
    if (!(period > 0)) {
        return CH_MON_READING_RATE_DEFAULT;
    }

    double errors[CH_MON_NUM_RATES];
    double min_error = INFINITY;
    for (uint8_t i = 0; i < CH_MON_NUM_RATES; i++) {
        double readings_per_second = ch_mon_exact_rate(ch_mon_rate(i));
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
        i = CH_MON_NUM_RATES - 1;
    }
    return ch_mon_rate(i);
}

static bb3_sample_format_t get_raw_format(uint32_t rate) {
    return rate > MAX_INT24_RATE ? BB3_SAMPLE_FORMAT_INT16 : BB3_SAMPLE_FORMAT_INT24;
}

// After the FIELD_STREAM records of a frame: switches the ADC to the rate the
// streams need.
static void streams_update_rate(float min_raw_period) {
    uint32_t rate = get_needed_rate(min_raw_period);
    if (rate == hw_mon_reading_rate()) {
        return;
    }

    // the end only after a successful begin (see hw_mon_rate_switch_begin)
    uint32_t reading;
    if (hw_mon_rate_switch_begin(rate, &reading)) {
        bb3_streams_change_rate(ch_mon_exact_rate(rate), reading, get_raw_format(rate));
        hw_mon_rate_switch_end();
    }
}

////////////////////////////////////////////////////////////////////////////////

static const bb3_streams_callbacks_t callbacks = {
    .get_readings_taken = hw_mon_readings_taken,
    .get_oldest_reading = hw_mon_oldest_reading,
    .get_raw = get_raw,
    .get_transform = ch_get_mon_transform,
    .on_streams_changed = streams_update_rate,
    .get_sync_position = hw_mon_sync_position,
};

void streams_init(void) {
    uint32_t rate = hw_mon_reading_rate();
    bb3_streams_init(stream_states, stream_defs, DCP405_NUM_STREAMS, &callbacks, ch_mon_exact_rate(rate), CH_MON_RAW_BITS, get_raw_format(rate));
}
