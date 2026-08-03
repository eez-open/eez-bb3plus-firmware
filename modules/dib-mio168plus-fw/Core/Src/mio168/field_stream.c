#include "mio168.h"
#include "field_stream.h"

#include "assets.h"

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
    bb3p_fs_init(stream_defs, BB3P_FS_MAX_STREAMS, &raw_readings, AIN_READINGS_PER_SECOND, AIN_WINDOW_READINGS);
}

void fs_set_readings_per_second(double readings_per_second) {
    bb3p_fs_set_readings_per_second(readings_per_second);
}

void fs_on_window(const float *ain, uint8_t din, uint32_t end_seq) {
    for (uint8_t i = 0; i < AIN_NUM_CHANNELS; i++) {
        bb3p_fs_push_window(STREAM_AIN1 + i, ain[i], AIN_WINDOW_READINGS, end_seq);
    }
    bb3p_fs_push_bits(STREAM_DIN, din, AIN_WINDOW_READINGS, end_seq);
}

#include "../../../../eez-bb3plus-cm5-firmware/bb3-plus-dib-interface/bb3p-field-stream.c"
