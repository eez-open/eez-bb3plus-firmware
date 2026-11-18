#include "module.h"

////////////////////////////////////////////////////////////////////////////////
// The sample streams, for the YT graphs and data logging. The runtime sends
// each reading as a sample, BB3+ averages them over the periods it needs.
// See "Sample streams" in docs/module_firmware.md.
//
// The hardware takes READINGS_PER_SECOND readings per second. One stream of
// each kind:
//
//   u.mon, i.mon  BB3_STREAM_KIND_RAW: the raw ADC reading with its transform
//                 (10000 samples per second)
//   din           BB3_STREAM_KIND_BITS: the digital input pins at the reading
//
// p.mon is not streamed. The YT graph draws the power as the product of u.mon
// and i.mon, and data logging computes it the same way.

static bb3_stream_state_t stream_states[DEMO_NUM_STREAMS];

static const bb3_stream_def_t stream_defs[DEMO_NUM_STREAMS] = {
    { MODULE_FIELD_U(MODULE_U_MON), BB3_STREAM_KIND_RAW, READING_U },
    { MODULE_FIELD_I(MODULE_I_MON), BB3_STREAM_KIND_RAW, READING_I },
    { MODULE_FIELD_DIN, BB3_STREAM_KIND_BITS, READING_DIN },
};

////////////////////////////////////////////////////////////////////////////////
// The readings, the callbacks of the runtime (bb3_streams_callbacks_t). The
// runtime sends the raw values with the transform, and BB3+ converts them to
// volts and amperes.

static float full_scale(uint8_t reading_channel) {
    return reading_channel == READING_U ? U_FULL_SCALE : I_FULL_SCALE;
}

static bool get_transform(uint8_t reading_channel, uint32_t reading, float *offset, float *scale, uint32_t *end_reading, bool *has_end) {
    (void)reading;
    (void)end_reading;
    *offset = 0;
    *scale = full_scale(reading_channel) / RAW_MAX;
    *has_end = false; // the conversion never changes, there is no range switching
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// The measured values for the pages, every millisecond. The streams don't use
// them, they read the readings themselves.

#define MEASURE_READINGS (READINGS_PER_SECOND / 1000)

// the first reading of the next millisecond
static uint32_t measure_start;

// The average value of the channel in the millisecond
static float get_value(uint8_t channel) {
    int64_t sum = 0;
    for (uint32_t i = 0; i < MEASURE_READINGS; i++) {
        int32_t raw;
        if (hw_get_reading(channel, measure_start + i, &raw)) {
            sum += raw;
        }
    }
    return (float)sum / MEASURE_READINGS / RAW_MAX * full_scale(channel);
}

void streams_tick(void) {
    uint32_t taken = hw_readings_taken();
    if (taken - measure_start < MEASURE_READINGS) {
        return;
    }
    // the newest whole millisecond
    measure_start = taken - MEASURE_READINGS;

    float u = get_value(READING_U);
    float i = get_value(READING_I);

    i = ch_get_i_mon(i);

    module_fields.u.mon = u;
    module_fields.i.mon = i;
    module_fields.p.mon = u * i;
    module_fields.din = hw_read_din();

    measure_start = taken;
}

////////////////////////////////////////////////////////////////////////////////

static const bb3_streams_callbacks_t callbacks = {
    .get_readings_taken = hw_readings_taken,
    .get_oldest_reading = hw_oldest_reading,
    .get_raw = hw_get_reading,
    .get_transform = get_transform,
    .get_sync_position = hw_sync_position,
};

void streams_init(void) {
    bb3_streams_init(stream_states, stream_defs, DEMO_NUM_STREAMS, &callbacks, READINGS_PER_SECOND, BB3_SAMPLE_FORMAT_INT24);
}
