#include "field_stream.h"

#include "assets.h"
#include "channel.h"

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
    BB3P_SAMPLE_FORMAT_INT16
};

void fs_init(uint32_t readings_per_second) {
    bb3p_fs_init(stream_defs, BB3P_FS_MAX_STREAMS, &raw_readings, readings_per_second, readings_per_second * FS_MIN_PERIOD_MS / 1000);
}

void fs_on_measurement(float u, float i, uint32_t num_readings, uint32_t end_seq) {
    bb3p_fs_push_window(STREAM_U, u, num_readings, end_seq);
    bb3p_fs_push_window(STREAM_I, i, num_readings, end_seq);
    bb3p_fs_push_window(STREAM_P, u * i, num_readings, end_seq);
}

#include "../../../../eez-bb3plus-cm5-firmware/bb3-plus-dib-interface/bb3p-field-stream.c"
