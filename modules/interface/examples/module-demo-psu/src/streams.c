#include "module.h"

////////////////////////////////////////////////////////////////////////////////
// The sample streams, for the YT graphs and data logging. The module feeds the
// measured values in, and the runtime sends them at the period BB3+ asked for.
// See "Sample streams" in docs/module_firmware.md.
//
// The hardware takes READINGS_PER_SECOND readings per second, and a window is
// 1 ms of them. Each kind of stream is used once:
//
//   u_mon, i_mon  BB3_STREAMS_RAW: up to one sample per reading, 10000 per second
//   p_mon         BB3_STREAMS_WINDOWS: one value per window, for a calculated value
//   din           BB3_STREAMS_BITS: the digital input pins

#define WINDOW_READINGS 10

// The index in stream_defs
#define STREAM_U 0
#define STREAM_I 1
#define STREAM_P 2
#define STREAM_DIN 3

static const bb3_stream_def_t stream_defs[BB3_MAX_STREAMS] = {
    { MODULE_FIELD_U_MON, BB3_STREAMS_RAW, READING_U },
    { MODULE_FIELD_I_MON, BB3_STREAMS_RAW, READING_I },
    { MODULE_FIELD_P_MON, BB3_STREAMS_WINDOWS, 0 },
    { MODULE_FIELD_DIN, BB3_STREAMS_BITS, 0 },
};

// the first reading of the next window
static uint32_t window_start;

////////////////////////////////////////////////////////////////////////////////
// The raw readings. Sending them instead of float values saves bandwidth: BB3+
// gets the scale with the samples and does the conversion.

static float full_scale(uint8_t channel) {
    return channel == READING_U ? U_FULL_SCALE : I_FULL_SCALE;
}

static bool get_transform(uint8_t channel, uint32_t seq, float *offset, float *scale, uint32_t *end_seq, bool *has_end) {
    (void)seq;
    (void)end_seq;
    *offset = 0;
    *scale = full_scale(channel) / RAW_MAX;
    *has_end = false; // the conversion never changes, there is no range switching
    return true;
}

static const bb3_streams_raw_t raw_readings = {
    .write_seq = hw_readings_taken,
    .oldest_seq = hw_oldest_reading,
    .get_raw = hw_get_reading,
    .get_transform = get_transform,
    // .raw_to_value is only for a conversion that isn't linear
    .one_reading_format = BB3_SAMPLE_FORMAT_INT24,
};

////////////////////////////////////////////////////////////////////////////////

// The value of the channel in the window
static float get_window_value(uint8_t channel) {
    int64_t sum = 0;
    for (uint32_t i = 0; i < WINDOW_READINGS; i++) {
        int32_t raw;
        if (hw_get_reading(channel, window_start + i, &raw)) {
            sum += raw;
        }
    }
    return (float)sum / WINDOW_READINGS / RAW_MAX * full_scale(channel);
}

void streams_tick(void) {
    // the main loop can fall behind, but no window can be skipped
    while (hw_readings_taken() - window_start >= WINDOW_READINGS) {
        float u = get_window_value(READING_U);
        float i = get_window_value(READING_I);
        uint8_t din = hw_read_din();

        uint32_t window_end = window_start + WINDOW_READINGS;
        window_start = window_end;

        bb3_streams_push_window(STREAM_U, u, WINDOW_READINGS, window_end);
        bb3_streams_push_window(STREAM_I, i, WINDOW_READINGS, window_end);
        bb3_streams_push_window(STREAM_P, u * i, WINDOW_READINGS, window_end);
        bb3_streams_push_bits(STREAM_DIN, din, WINDOW_READINGS, window_end);

        // the push functions don't touch the fields, and the pages show these
        module_fields.u_mon = u;
        module_fields.i_mon = i;
        module_fields.p_mon = u * i;
        module_fields.din = din;
    }
}

void streams_init(void) {
    bb3_streams_init(stream_defs, BB3_MAX_STREAMS, &raw_readings, READINGS_PER_SECOND, WINDOW_READINGS);
}
