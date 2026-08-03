#include "field_stream.h"

#include <string.h>

#include "assets.h"
#include "channel.h"

#define FIELD_HEADER_SIZE (sizeof(uint16_t) + sizeof(uint32_t))

// raw formats: f32 offset, f32 scale after the samples header
#define RAW_TRANSFORM_SIZE (2 * sizeof(float))

// the stream is not one of the raw U and I streams
#define NO_RESOURCE 0xFF

enum {
    STATE_STOPPED,
    // FIELD_STREAM with BB3P_FIELD_STREAM_FLAG_START_ON_DIB_SYNC, waits for
    // the pulse after the next DIB_SYNC field (sync_seen)
    STATE_ARMED,
    STATE_RUNNING
};

typedef struct {
    // custom field index (tag - BB3P_CUSTOM_FIELD_TAG_START)
    uint16_t field_index;
    // CH_RESOURCE_U or CH_RESOURCE_I if the samples can be made from the raw
    // readings, NO_RESOURCE if not
    uint8_t resource;

    // from the last FIELD_STREAM, period_readings 0 - stopped
    uint8_t generation;
    uint8_t state;
    bool sync_seen;
    uint32_t period_readings;
    float period;
    // the samples are made from the raw readings
    bool raw;

    // ADC reading the sample base_seq starts at (STATE_RUNNING), moved
    // forward from time to time (rebase), so the readings since it fit in
    // int32_t
    uint32_t start_seq;
    uint32_t base_seq;

    // float samples: the sample being averaged, sum of value * readings and
    // the readings, and the sequence number of the next sample, the samples
    // not sent yet are in the ring at seq % FS_RING_SIZE
    double sum;
    uint32_t readings;
    uint32_t write_seq;
    float ring[FS_RING_SIZE];
} fs_stream_t;

static fs_stream_t streams[FS_NUM_STREAMS];

static uint32_t readings_per_second;

// The link the last DIB_SYNC field was received over (NULL after its pulse)
// and its sequence number.
static fs_link_t *sync_link;
static uint32_t sync_link_seq;

// DIB SYNC pulse not handled yet (handle_pulse) and the reading at it
static volatile bool pulse_pending;
static volatile uint32_t pulse_seq;

void fs_init(uint32_t readings_per_second_) {
    readings_per_second = readings_per_second_;

    memset(streams, 0, sizeof(streams));
    streams[0].field_index = BB3P_CUSTOM_FIELD_TAG_CH_U_MON - BB3P_CUSTOM_FIELD_TAG_START;
    streams[0].resource = CH_RESOURCE_U;
    streams[1].field_index = BB3P_CUSTOM_FIELD_TAG_CH_I_MON - BB3P_CUSTOM_FIELD_TAG_START;
    streams[1].resource = CH_RESOURCE_I;
    streams[2].field_index = BB3P_CUSTOM_FIELD_TAG_CH_P_MON - BB3P_CUSTOM_FIELD_TAG_START;
    streams[2].resource = NO_RESOURCE;

    sync_link = NULL;
    pulse_pending = false;
}

static uint32_t window_readings(void) {
    return readings_per_second * FS_MIN_PERIOD_MS / 1000;
}

static void start_stream(fs_stream_t *stream, uint32_t seq) {
    stream->state = STATE_RUNNING;
    stream->start_seq = seq;
    stream->base_seq = 0;
    stream->sum = 0;
    stream->readings = 0;
    stream->write_seq = 0;
}

// Keeps the readings since start_seq below 2^30 (2.3 hours at 128 kSPS), by
// whole samples.
static void rebase(fs_stream_t *stream, uint32_t seq) {
    if (stream->state != STATE_RUNNING || (int32_t)(seq - stream->start_seq) < (1 << 30)) {
        return;
    }
    uint32_t n = (1U << 29) / stream->period_readings;
    stream->start_seq += n * stream->period_readings;
    stream->base_seq += n;
}

// The DIB SYNC pulse: the armed streams start at it and the positions of the
// streams at it go to the link that got the DIB_SYNC field. Called before the
// streams change, so the positions are of the streams as they were at the
// pulse.
static void handle_pulse(void) {
    if (!pulse_pending) {
        return;
    }
    uint32_t seq = pulse_seq;
    pulse_pending = false;

    fs_link_t *link = sync_link;
    if (!link) {
        // DIB SYNC of the other modules
        return;
    }
    sync_link = NULL;

    link->sync_seq = sync_link_seq;
    link->sync_count = 0;

    for (int i = 0; i < FS_NUM_STREAMS; i++) {
        fs_stream_t *stream = &streams[i];
        fs_sync_entry_t *entry = &link->sync[link->sync_count];

        if (stream->state == STATE_ARMED && stream->sync_seen) {
            start_stream(stream, seq);
            entry->seq = 0;
            entry->fraction = 0;
            entry->flags = BB3P_FIELD_SYNC_FLAG_STARTED;
        } else if (stream->state == STATE_RUNNING) {
            uint32_t readings = seq - stream->start_seq;
            if ((int32_t)readings < 0) {
                // started after the pulse
                continue;
            }
            entry->seq = stream->base_seq + readings / stream->period_readings;
            entry->fraction = (float)(readings % stream->period_readings) / stream->period_readings;
            entry->flags = 0;
        } else {
            continue;
        }

        entry->field_index = stream->field_index;
        entry->generation = stream->generation;
        link->sync_count++;
    }

    link->sync_pending = link->sync_count > 0;
}

void fs_on_stream_field(const uint8_t *value, uint32_t length) {
    // u16 field index, u8 generation, u8 flags, f32 period
    if (length != 2 * sizeof(uint16_t) + sizeof(float)) {
        return;
    }

    handle_pulse();

    uint16_t field_index;
    float period;
    memcpy(&field_index, value, sizeof(field_index));
    uint8_t flags = value[3];
    memcpy(&period, value + 4, sizeof(period));

    for (int i = 0; i < FS_NUM_STREAMS; i++) {
        fs_stream_t *stream = &streams[i];
        if (stream->field_index != field_index) {
            continue;
        }

        // restart: the samples not sent yet are dropped, the links see the
        // new generation and start from sequence number 0
        stream->generation = value[2];
        stream->state = STATE_STOPPED;
        stream->sum = 0;
        stream->readings = 0;
        stream->write_seq = 0;

        if (!(period > 0) || readings_per_second == 0) {
            stream->period_readings = 0;
            stream->period = 0;
            return;
        }

        // rounded to the ADC readings, the U and I streams can be as fast as
        // the ADC, the others at least the measurement window
        uint32_t min_period_readings = stream->resource != NO_RESOURCE ? 1 : window_readings();
        double period_readings = (double)period * readings_per_second + 0.5;
        if (period_readings < min_period_readings) {
            period_readings = min_period_readings;
        } else if (period_readings > UINT32_MAX) {
            period_readings = UINT32_MAX;
        }
        stream->period_readings = (uint32_t)period_readings;
        stream->period = (float)((double)stream->period_readings / readings_per_second);
        stream->raw = stream->period_readings < window_readings();

        if (flags & BB3P_FIELD_STREAM_FLAG_START_ON_DIB_SYNC) {
            stream->state = STATE_ARMED;
            stream->sync_seen = false;
        } else {
            start_stream(stream, hw_mon_write_seq());
        }
        return;
    }
}

void fs_on_dib_sync_field(fs_link_t *link, uint32_t seq) {
    // the pulse of the previous DIB_SYNC is always before this one
    handle_pulse();

    sync_link = link;
    sync_link_seq = seq;

    for (int i = 0; i < FS_NUM_STREAMS; i++) {
        if (streams[i].state == STATE_ARMED) {
            streams[i].sync_seen = true;
        }
    }
}

void fs_on_dib_sync_pulse(uint32_t seq) {
    pulse_seq = seq;
    pulse_pending = true;
}

// Adds the value of the readings [end_seq - num_readings, end_seq) to the
// float stream: a sample is made each time the readings reach the stream
// period, a window that spans the end of the period is split between the two
// samples. The readings before the stream start are skipped.
static void push(fs_stream_t *stream, float value, uint32_t num_readings, uint32_t end_seq) {
    if (stream->state != STATE_RUNNING || stream->raw) {
        return;
    }

    uint32_t since_start = end_seq - stream->start_seq;
    if ((int32_t)since_start <= 0) {
        return;
    }
    if (num_readings > since_start) {
        num_readings = since_start;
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

void fs_on_measurement(float u, float i, uint32_t num_readings, uint32_t end_seq) {
    handle_pulse();

    for (int j = 0; j < FS_NUM_STREAMS; j++) {
        rebase(&streams[j], end_seq);
    }

    push(&streams[0], u, num_readings, end_seq);
    push(&streams[1], i, num_readings, end_seq);
    push(&streams[2], u * i, num_readings, end_seq);
}

////////////////////////////////////////////////////////////////////////////////

// Field header and samples header of a chunk of count samples of the stream
// from the sequence number seq, returns the position after them.
static uint8_t *put_chunk_header(uint8_t *p, const fs_stream_t *stream, uint8_t format, uint32_t count, uint32_t seq, uint32_t samples_length) {
    uint16_t tag = BB3P_FIELD_TAG_FIELD_SAMPLES;
    uint32_t length = BB3P_FIELD_SAMPLES_HEADER_SIZE + samples_length;
    memcpy(p, &tag, sizeof(tag));
    memcpy(p + sizeof(tag), &length, sizeof(length));
    p += FIELD_HEADER_SIZE;

    uint16_t count16 = (uint16_t)count;
    memcpy(p, &stream->field_index, sizeof(uint16_t));
    p[2] = stream->generation;
    p[3] = format;
    p[4] = 0; // flags
    p[5] = 0; // reserved
    memcpy(p + 6, &count16, sizeof(count16));
    memcpy(p + 8, &seq, sizeof(seq));
    memcpy(p + 12, &stream->period, sizeof(float));
    return p + BB3P_FIELD_SAMPLES_HEADER_SIZE;
}

// Number of the samples of the stream not sent over the link yet (and
// moves the link past the samples that are lost).
static uint32_t get_available(fs_link_t *link, int i) {
    fs_stream_t *stream = &streams[i];

    if (link->generation[i] != stream->generation) {
        link->generation[i] = stream->generation;
        link->read_seq[i] = 0;
    }

    if (stream->state != STATE_RUNNING) {
        return 0;
    }

    if (!stream->raw) {
        uint32_t available = stream->write_seq - link->read_seq[i];
        if ((int32_t)available < 0) {
            link->read_seq[i] = stream->write_seq;
            return 0;
        }
        if (available > FS_RING_SIZE) {
            // the oldest samples are lost, BB3+ sees the sequence number jump
            link->read_seq[i] = stream->write_seq - FS_RING_SIZE;
            available = FS_RING_SIZE;
        }
        return available;
    }

    uint32_t k = stream->period_readings;
    uint32_t write_seq = hw_mon_write_seq();
    rebase(stream, write_seq);

    // the readings of the oldest sample not sent yet are not kept any more
    uint32_t oldest = hw_mon_oldest_seq() - stream->start_seq;
    if ((int32_t)oldest > 0) {
        uint32_t min_seq = stream->base_seq + (oldest + k - 1) / k;
        if ((int32_t)(link->read_seq[i] - min_seq) < 0) {
            link->read_seq[i] = min_seq;
        }
    }

    uint32_t taken = write_seq - stream->start_seq;
    if ((int32_t)taken <= 0) {
        return 0;
    }
    uint32_t available = stream->base_seq + taken / k - link->read_seq[i];
    return (int32_t)available > 0 ? available : 0;
}

static uint32_t put_float_samples(fs_link_t *link, int i, uint32_t available, uint8_t *frame, uint32_t pos, uint32_t end) {
    fs_stream_t *stream = &streams[i];

    uint32_t header_size = FIELD_HEADER_SIZE + BB3P_FIELD_SAMPLES_HEADER_SIZE;
    if (pos + header_size + sizeof(float) > end) {
        return pos;
    }
    uint32_t count = (end - pos - header_size) / sizeof(float);
    if (count > available) {
        count = available;
    }

    uint32_t seq = link->read_seq[i];
    uint8_t *p = put_chunk_header(frame + pos, stream, BB3P_SAMPLE_FORMAT_FLOAT, count, seq, count * sizeof(float));
    for (uint32_t j = 0; j < count; j++) {
        memcpy(p, &stream->ring[(seq + j) % FS_RING_SIZE], sizeof(float));
        p += sizeof(float);
    }

    link->read_seq[i] = seq + count;
    return (uint32_t)(p - frame);
}

static int32_t get_raw(const fs_stream_t *stream, uint32_t seq) {
    int32_t u_raw = 0;
    int32_t i_raw = 0;
    hw_get_mon_reading(seq, &u_raw, &i_raw);
    return stream->resource == CH_RESOURCE_U ? u_raw : i_raw;
}

// One chunk of raw samples, all with the transform of the first one. A sample
// that spans a change of the transform (current range) is sent alone as
// float, so is every sample if the calibration is not linear.
static uint32_t put_raw_samples(fs_link_t *link, int i, uint32_t available, uint8_t *frame, uint32_t pos, uint32_t end) {
    fs_stream_t *stream = &streams[i];
    uint32_t k = stream->period_readings;
    uint32_t seq = link->read_seq[i];
    uint32_t first = stream->start_seq + (seq - stream->base_seq) * k;

    float offset, scale;
    uint32_t end_seq;
    bool has_end;
    bool linear = ch_get_mon_transform(stream->resource, first, &offset, &scale, &end_seq, &has_end);
    if (linear && has_end) {
        // whole samples with this transform
        uint32_t n = (end_seq - first) / k;
        if (n == 0) {
            linear = false;
            available = 1;
        } else if (available > n) {
            available = n;
        }
    }

    uint8_t format;
    uint32_t sample_size;
    uint32_t header_size = FIELD_HEADER_SIZE + BB3P_FIELD_SAMPLES_HEADER_SIZE;
    if (!linear) {
        format = BB3P_SAMPLE_FORMAT_FLOAT;
        sample_size = sizeof(float);
    } else {
        // i16 is enough for one reading at 128 kSPS (16.1 effective bits),
        // the average of more is i24
        format = k == 1 ? BB3P_SAMPLE_FORMAT_INT16 : BB3P_SAMPLE_FORMAT_INT24;
        sample_size = k == 1 ? 2 : 3;
        header_size += RAW_TRANSFORM_SIZE;
    }

    if (pos + header_size + sample_size > end) {
        return pos;
    }
    uint32_t count = (end - pos - header_size) / sample_size;
    if (count > available) {
        count = available;
    }
    if (count > 0xFFFF) {
        count = 0xFFFF;
    }

    uint32_t samples_length = count * sample_size + (linear ? RAW_TRANSFORM_SIZE : 0);
    uint8_t *p = put_chunk_header(frame + pos, stream, format, count, seq, samples_length);

    if (format == BB3P_SAMPLE_FORMAT_INT16) {
        // the top 16 bits of the reading
        scale *= 256.0f;
    }
    if (linear) {
        memcpy(p, &offset, sizeof(float));
        memcpy(p + sizeof(float), &scale, sizeof(float));
        p += RAW_TRANSFORM_SIZE;
    }

    uint32_t reading = first;
    for (uint32_t j = 0; j < count; j++) {
        if (format == BB3P_SAMPLE_FORMAT_INT16) {
            int32_t value = (get_raw(stream, reading) + 128) >> 8;
            if (value > INT16_MAX) {
                value = INT16_MAX;
            }
            int16_t value16 = (int16_t)value;
            memcpy(p, &value16, sizeof(value16));
            p += sizeof(value16);
            reading++;
        } else if (format == BB3P_SAMPLE_FORMAT_INT24) {
            int32_t sum = 0;
            for (uint32_t m = 0; m < k; m++) {
                sum += get_raw(stream, reading++);
            }
            int32_t avg = (sum >= 0 ? sum + (int32_t)(k / 2) : sum - (int32_t)(k / 2)) / (int32_t)k;
            p[0] = (uint8_t)avg;
            p[1] = (uint8_t)(avg >> 8);
            p[2] = (uint8_t)(avg >> 16);
            p += 3;
        } else {
            float sum = 0;
            for (uint32_t m = 0; m < k; m++) {
                sum += ch_mon_raw_to_value(stream->resource, reading, (float)get_raw(stream, reading));
                reading++;
            }
            float value = sum / k;
            memcpy(p, &value, sizeof(float));
            p += sizeof(float);
        }
    }

    link->read_seq[i] = seq + count;
    return (uint32_t)(p - frame);
}

uint32_t fs_put_samples(fs_link_t *link, uint8_t *frame, uint32_t pos, uint32_t frame_size) {
    handle_pulse();

    if (link->sync_pending) {
        uint32_t length = BB3P_FIELD_SYNC_HEADER_SIZE + link->sync_count * BB3P_FIELD_SYNC_ENTRY_SIZE;
        if (pos + FIELD_HEADER_SIZE + length <= frame_size) {
            uint8_t *p = frame + pos;
            uint16_t tag = BB3P_FIELD_TAG_FIELD_SYNC;
            memcpy(p, &tag, sizeof(tag));
            memcpy(p + sizeof(tag), &length, sizeof(length));
            p += FIELD_HEADER_SIZE;

            memcpy(p, &link->sync_seq, sizeof(uint32_t));
            p[4] = link->sync_count;
            p[5] = 0;
            p[6] = 0;
            p[7] = 0;
            p += BB3P_FIELD_SYNC_HEADER_SIZE;

            for (uint8_t j = 0; j < link->sync_count; j++) {
                const fs_sync_entry_t *entry = &link->sync[j];
                memcpy(p, &entry->field_index, sizeof(uint16_t));
                p[2] = entry->generation;
                p[3] = entry->flags;
                memcpy(p + 4, &entry->seq, sizeof(uint32_t));
                memcpy(p + 8, &entry->fraction, sizeof(float));
                p += BB3P_FIELD_SYNC_ENTRY_SIZE;
            }

            pos += FIELD_HEADER_SIZE + length;
            link->sync_pending = false;
        }
    }

    uint32_t available[FS_NUM_STREAMS];
    int num_with_samples = 0;
    for (int i = 0; i < FS_NUM_STREAMS; i++) {
        available[i] = get_available(link, i);
        if (available[i] > 0) {
            num_with_samples++;
        }
    }

    // each stream gets an equal part of the rest of the frame, the float
    // streams (few samples) first, so the raw ones get what they leave, a
    // raw stream can need more than one chunk (transform changes)
    for (int n = 0; n < 2 * FS_NUM_STREAMS && num_with_samples > 0; n++) {
        int i = n % FS_NUM_STREAMS;
        if (available[i] == 0 || streams[i].raw != (n >= FS_NUM_STREAMS)) {
            continue;
        }

        uint32_t end = pos + (frame_size - pos) / num_with_samples;
        num_with_samples--;

        if (!streams[i].raw) {
            pos = put_float_samples(link, i, available[i], frame, pos, end);
        } else {
            while (available[i] > 0) {
                uint32_t read_seq = link->read_seq[i];
                uint32_t new_pos = put_raw_samples(link, i, available[i], frame, pos, end);
                if (new_pos == pos) {
                    break;
                }
                pos = new_pos;
                available[i] -= link->read_seq[i] - read_seq;
            }
        }
    }

    return pos;
}
