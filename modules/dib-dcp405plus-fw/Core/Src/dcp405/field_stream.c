#include "field_stream.h"

#include <string.h>

#include "assets.h"

#define FIELD_HEADER_SIZE (sizeof(uint16_t) + sizeof(uint32_t))

typedef struct {
    // custom field index (tag - BB3P_CUSTOM_FIELD_TAG_START)
    uint16_t field_index;

    // from the last FIELD_STREAM, period_readings 0 - stopped
    uint8_t generation;
    uint32_t period_readings;
    float period;

    // sample being averaged: sum of value * readings and the readings
    double sum;
    uint32_t readings;

    // sequence number of the next sample, the samples not sent yet are in the
    // ring at seq % FS_RING_SIZE
    uint32_t write_seq;
    float ring[FS_RING_SIZE];
} fs_stream_t;

static fs_stream_t streams[FS_NUM_STREAMS];

static uint32_t readings_per_second;

void fs_init(uint32_t readings_per_second_) {
    readings_per_second = readings_per_second_;

    memset(streams, 0, sizeof(streams));
    streams[0].field_index = BB3P_CUSTOM_FIELD_TAG_CH_U_MON - BB3P_CUSTOM_FIELD_TAG_START;
    streams[1].field_index = BB3P_CUSTOM_FIELD_TAG_CH_I_MON - BB3P_CUSTOM_FIELD_TAG_START;
    streams[2].field_index = BB3P_CUSTOM_FIELD_TAG_CH_P_MON - BB3P_CUSTOM_FIELD_TAG_START;
}

void fs_on_stream_field(const uint8_t *value, uint32_t length) {
    // u16 field index, u8 generation, u8 flags, f32 period
    if (length != 2 * sizeof(uint16_t) + sizeof(float)) {
        return;
    }

    uint16_t field_index;
    float period;
    memcpy(&field_index, value, sizeof(field_index));
    memcpy(&period, value + 4, sizeof(period));

    for (int i = 0; i < FS_NUM_STREAMS; i++) {
        fs_stream_t *stream = &streams[i];
        if (stream->field_index != field_index) {
            continue;
        }

        // restart: the samples not sent yet are dropped, the links see the
        // new generation and start from sequence number 0
        stream->generation = value[2];
        stream->sum = 0;
        stream->readings = 0;
        stream->write_seq = 0;

        if (!(period > 0) || readings_per_second == 0) {
            stream->period_readings = 0;
            stream->period = 0;
            return;
        }

        // rounded to the ADC readings, at least the measurement window
        uint32_t min_period_readings = readings_per_second * FS_MIN_PERIOD_MS / 1000;
        double period_readings = (double)period * readings_per_second + 0.5;
        if (period_readings < min_period_readings) {
            period_readings = min_period_readings;
        } else if (period_readings > UINT32_MAX) {
            period_readings = UINT32_MAX;
        }
        stream->period_readings = (uint32_t)period_readings;
        stream->period = (float)((double)stream->period_readings / readings_per_second);
        return;
    }
}

// Adds the value that lasted num_readings ADC readings to the stream: a sample
// is made each time the readings reach the stream period, a window that
// spans the end of the period is split between the two samples.
static void push(fs_stream_t *stream, float value, uint32_t num_readings) {
    if (stream->period_readings == 0) {
        return;
    }

    while (num_readings > 0) {
        uint32_t n = stream->period_readings - stream->readings;
        if (n > num_readings) {
            n = num_readings;
        }
        stream->sum += (double)value * n;
        stream->readings += n;
        num_readings -= n;

        if (stream->readings == stream->period_readings) {
            stream->ring[stream->write_seq % FS_RING_SIZE] = (float)(stream->sum / stream->readings);
            stream->write_seq++;
            stream->sum = 0;
            stream->readings = 0;
        }
    }
}

void fs_on_measurement(float u, float i, uint32_t num_readings) {
    push(&streams[0], u, num_readings);
    push(&streams[1], i, num_readings);
    push(&streams[2], u * i, num_readings);
}

uint32_t fs_put_samples(fs_link_t *link, uint8_t *frame, uint32_t pos, uint32_t frame_size) {
    for (int i = 0; i < FS_NUM_STREAMS; i++) {
        fs_stream_t *stream = &streams[i];
        if (stream->period_readings == 0) {
            continue;
        }

        if (link->generation[i] != stream->generation) {
            link->generation[i] = stream->generation;
            link->read_seq[i] = 0;
        }

        uint32_t available = stream->write_seq - link->read_seq[i];
        if ((int32_t)available < 0) {
            link->read_seq[i] = stream->write_seq;
            continue;
        }
        if (available > FS_RING_SIZE) {
            // the oldest samples are lost, BB3+ sees the sequence number jump
            link->read_seq[i] = stream->write_seq - FS_RING_SIZE;
            available = FS_RING_SIZE;
        }
        if (available == 0) {
            continue;
        }

        uint32_t header_size = FIELD_HEADER_SIZE + BB3P_FIELD_SAMPLES_HEADER_SIZE;
        if (pos + header_size + sizeof(float) > frame_size) {
            break;
        }
        uint32_t count = (frame_size - pos - header_size) / sizeof(float);
        if (count > available) {
            count = available;
        }

        // field header
        uint8_t *p = frame + pos;
        uint16_t tag = BB3P_FIELD_TAG_FIELD_SAMPLES;
        uint32_t length = BB3P_FIELD_SAMPLES_HEADER_SIZE + count * sizeof(float);
        memcpy(p, &tag, sizeof(tag));
        memcpy(p + sizeof(tag), &length, sizeof(length));
        p += FIELD_HEADER_SIZE;

        // samples header
        uint16_t count16 = (uint16_t)count;
        uint32_t seq = link->read_seq[i];
        memcpy(p, &stream->field_index, sizeof(uint16_t));
        p[2] = stream->generation;
        p[3] = BB3P_SAMPLE_FORMAT_FLOAT;
        p[4] = 0; // flags
        p[5] = 0; // reserved
        memcpy(p + 6, &count16, sizeof(count16));
        memcpy(p + 8, &seq, sizeof(seq));
        memcpy(p + 12, &stream->period, sizeof(float));
        p += BB3P_FIELD_SAMPLES_HEADER_SIZE;

        for (uint32_t j = 0; j < count; j++) {
            memcpy(p, &stream->ring[(seq + j) % FS_RING_SIZE], sizeof(float));
            p += sizeof(float);
        }

        link->read_seq[i] = seq + count;
        pos += FIELD_HEADER_SIZE + length;
    }

    return pos;
}
