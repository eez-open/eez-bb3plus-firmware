// Module side of the field sample streams, see bb3p-field-stream.h. Compiled
// as a part of a module source file (#include), with BB3P_FS_MAX_STREAMS
// defined by the module.

#include "bb3p-field-stream.h"
#include "bb3p-dib-module.h"

#include <math.h>
#include <string.h>

#define BB3P_FS_FIELD_HEADER_SIZE (sizeof(uint16_t) + sizeof(uint32_t))

// raw formats: f32 offset, f32 scale after the samples header
#define BB3P_FS_RAW_TRANSFORM_SIZE (2 * sizeof(float))

enum {
    BB3P_FS_STOPPED,
    // FIELD_STREAM with BB3P_FIELD_STREAM_FLAG_START_ON_DIB_SYNC, waits for
    // the pulse after the next DIB_SYNC field (sync_seen)
    BB3P_FS_ARMED,
    BB3P_FS_RUNNING
};

typedef struct {
    bb3p_fs_stream_def_t def;

    // from the last FIELD_STREAM, period_readings 0 - stopped, period the one
    // in the readings, requested_period the one asked for
    uint8_t generation;
    uint8_t state;
    bool sync_seen;
    uint32_t period_readings;
    float period;
    float requested_period;
    // the samples are made from the raw readings
    bool raw;

    // reading the sample base_seq starts at (BB3P_FS_RUNNING), moved forward
    // from time to time (bb3p_fs_rebase), so the readings since it fit in
    // int32_t
    uint32_t start_seq;
    uint32_t base_seq;

    // window and bits samples: the sample being made, sum of value * readings
    // and the readings, and the sequence number of the next sample, the
    // samples not sent yet are in the ring at seq % BB3P_FS_RING_SIZE
    double sum;
    uint32_t readings;
    uint32_t write_seq;
    float ring[BB3P_FS_RING_SIZE];
} bb3p_fs_stream_t;

static bb3p_fs_stream_t bb3p_fs_streams[BB3P_FS_MAX_STREAMS];
static uint8_t bb3p_fs_num_streams;

static const bb3p_fs_raw_t *bb3p_fs_raw;
static double bb3p_fs_readings_per_second;
static uint32_t bb3p_fs_window_readings;
static uint8_t bb3p_fs_one_reading_format;

// end of the last pushed window, the readings taken so far if the module has
// no raw readings
static uint32_t bb3p_fs_last_end_seq;

// The link the last DIB_SYNC field was received over (NULL after its pulse)
// and its sequence number.
static bb3p_fs_link_t *bb3p_fs_sync_link;
static uint32_t bb3p_fs_sync_link_seq;

// DIB SYNC pulse not handled yet (bb3p_fs_handle_pulse) and the reading at it
static volatile bool bb3p_fs_pulse_pending;
static volatile uint32_t bb3p_fs_pulse_seq;
static volatile float bb3p_fs_pulse_fraction;

void bb3p_fs_init(const bb3p_fs_stream_def_t *defs, uint8_t num_streams, const bb3p_fs_raw_t *raw, double readings_per_second, uint32_t window_readings) {
    memset(bb3p_fs_streams, 0, sizeof(bb3p_fs_streams));
    if (num_streams > BB3P_FS_MAX_STREAMS) {
        num_streams = BB3P_FS_MAX_STREAMS;
    }
    for (uint8_t i = 0; i < num_streams; i++) {
        bb3p_fs_streams[i].def = defs[i];
    }
    bb3p_fs_num_streams = num_streams;

    bb3p_fs_raw = raw;
    bb3p_fs_readings_per_second = readings_per_second;
    bb3p_fs_window_readings = window_readings > 0 ? window_readings : 1;
    bb3p_fs_one_reading_format = raw ? raw->one_reading_format : BB3P_SAMPLE_FORMAT_INT24;

    bb3p_fs_last_end_seq = 0;
    bb3p_fs_sync_link = NULL;
    bb3p_fs_pulse_pending = false;
}

static uint32_t bb3p_fs_write_seq(void) {
    return bb3p_fs_raw ? bb3p_fs_raw->write_seq() : bb3p_fs_last_end_seq;
}

void bb3p_fs_set_readings_per_second(double readings_per_second) {
    bb3p_fs_readings_per_second = readings_per_second;
}

void bb3p_fs_set_one_reading_format(uint8_t format) {
    bb3p_fs_one_reading_format = format;
}

// The period of the stream in the readings at the current rate, from the
// period asked for: rounded to the readings, the raw streams can be as fast
// as the readings, the others at least a window.
static void bb3p_fs_set_period(bb3p_fs_stream_t *stream) {
    uint32_t min_period_readings = stream->def.kind == BB3P_FS_RAW && bb3p_fs_raw ? 1 : bb3p_fs_window_readings;
    double period_readings = (double)stream->requested_period * bb3p_fs_readings_per_second + 0.5;
    if (period_readings < min_period_readings) {
        period_readings = min_period_readings;
    } else if (period_readings > (1U << 29)) {
        period_readings = (1U << 29);
    }
    stream->period_readings = (uint32_t)period_readings;
    stream->period = (float)((double)stream->period_readings / bb3p_fs_readings_per_second);
    // shorter than a window in time, not in the rounded readings: at a low
    // rate the window can be one reading, a shorter period is then that one
    // reading until the module changes the rate for it (bb3p_fs_change_rate
    // keeps the stream raw)
    stream->raw = stream->def.kind == BB3P_FS_RAW && bb3p_fs_raw &&
        (double)stream->requested_period * bb3p_fs_readings_per_second < bb3p_fs_window_readings;
}

float bb3p_fs_get_min_raw_period(void) {
    float min_period = 0;
    for (uint8_t i = 0; i < bb3p_fs_num_streams; i++) {
        const bb3p_fs_stream_t *stream = &bb3p_fs_streams[i];
        if (stream->def.kind == BB3P_FS_RAW && stream->state != BB3P_FS_STOPPED && stream->requested_period > 0 &&
            (min_period == 0 || stream->requested_period < min_period)) {
            min_period = stream->requested_period;
        }
    }
    return min_period;
}

static void bb3p_fs_start(bb3p_fs_stream_t *stream, uint32_t seq) {
    stream->state = BB3P_FS_RUNNING;
    stream->start_seq = seq;
    stream->base_seq = 0;
    stream->sum = 0;
    stream->readings = 0;
    stream->write_seq = 0;
}

// Keeps the readings since start_seq below 2^30 (2.3 hours at 128 kSPS), by
// whole samples.
static void bb3p_fs_rebase(bb3p_fs_stream_t *stream, uint32_t seq) {
    if (stream->state != BB3P_FS_RUNNING || (int32_t)(seq - stream->start_seq) < (1 << 30)) {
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
static void bb3p_fs_handle_pulse(void) {
    if (!bb3p_fs_pulse_pending) {
        return;
    }
    uint32_t seq = bb3p_fs_pulse_seq;
    float fraction = bb3p_fs_pulse_fraction;
    bb3p_fs_pulse_pending = false;

    bb3p_fs_link_t *link = bb3p_fs_sync_link;
    if (!link) {
        // DIB SYNC of the other modules
        return;
    }
    bb3p_fs_sync_link = NULL;

    link->sync_seq = bb3p_fs_sync_link_seq;
    link->sync_count = 0;

    for (uint8_t i = 0; i < bb3p_fs_num_streams; i++) {
        bb3p_fs_stream_t *stream = &bb3p_fs_streams[i];
        bb3p_fs_sync_entry_t *entry = &link->sync[link->sync_count];

        if (stream->state == BB3P_FS_ARMED && stream->sync_seen) {
            // the reading in progress is the first one of the first sample
            bb3p_fs_start(stream, seq);
            entry->seq = 0;
            entry->fraction = fraction / stream->period_readings;
            entry->flags = BB3P_FIELD_SYNC_FLAG_STARTED;
        } else if (stream->state == BB3P_FS_RUNNING) {
            uint32_t readings = seq - stream->start_seq;
            if ((int32_t)readings < 0) {
                // started after the pulse
                continue;
            }
            entry->seq = stream->base_seq + readings / stream->period_readings;
            entry->fraction = ((float)(readings % stream->period_readings) + fraction) / stream->period_readings;
            entry->flags = 0;
        } else {
            continue;
        }

        entry->field_index = stream->def.field_index;
        entry->generation = stream->generation;
        link->sync_count++;
    }

    link->sync_pending = link->sync_count > 0;
}

void bb3p_fs_on_stream_field(const uint8_t *value, uint32_t length) {
    // u16 field index, u8 generation, u8 flags, f32 period
    if (length != 2 * sizeof(uint16_t) + sizeof(float)) {
        return;
    }

    bb3p_fs_handle_pulse();

    uint16_t field_index;
    float period;
    memcpy(&field_index, value, sizeof(field_index));
    uint8_t flags = value[3];
    memcpy(&period, value + 4, sizeof(period));

    for (uint8_t i = 0; i < bb3p_fs_num_streams; i++) {
        bb3p_fs_stream_t *stream = &bb3p_fs_streams[i];
        if (stream->def.field_index != field_index) {
            continue;
        }

        // restart: the samples not sent yet are dropped, the links see the
        // new generation and start from sequence number 0
        stream->generation = value[2];
        stream->state = BB3P_FS_STOPPED;
        stream->sum = 0;
        stream->readings = 0;
        stream->write_seq = 0;

        if (!(period > 0) || !(bb3p_fs_readings_per_second > 0)) {
            stream->period_readings = 0;
            stream->period = 0;
            stream->requested_period = 0;
            return;
        }

        stream->requested_period = period;
        bb3p_fs_set_period(stream);

        if (flags & BB3P_FIELD_STREAM_FLAG_START_ON_DIB_SYNC) {
            stream->state = BB3P_FS_ARMED;
            stream->sync_seen = false;
        } else {
            bb3p_fs_start(stream, bb3p_fs_write_seq());
        }
        return;
    }
}

void bb3p_fs_on_dib_sync_field(bb3p_fs_link_t *link, uint32_t seq) {
    // the pulse of the previous DIB_SYNC is always before this one
    bb3p_fs_handle_pulse();

    bb3p_fs_sync_link = link;
    bb3p_fs_sync_link_seq = seq;

    for (uint8_t i = 0; i < bb3p_fs_num_streams; i++) {
        if (bb3p_fs_streams[i].state == BB3P_FS_ARMED) {
            bb3p_fs_streams[i].sync_seen = true;
        }
    }
}

void bb3p_fs_on_dib_sync_pulse(uint32_t seq, float fraction) {
    bb3p_fs_pulse_seq = seq;
    bb3p_fs_pulse_fraction = fraction >= 0 && fraction < 1.0f ? fraction : 0;
    bb3p_fs_pulse_pending = true;
}

void bb3p_fs_change_rate(double readings_per_second, uint32_t window_readings, uint32_t seq) {
    // the positions at the pulse before the change are by the old rate
    bb3p_fs_handle_pulse();

    if (!(readings_per_second > 0) || !(bb3p_fs_readings_per_second > 0)) {
        return;
    }
    double ratio = readings_per_second / bb3p_fs_readings_per_second;
    bb3p_fs_readings_per_second = readings_per_second;
    bb3p_fs_window_readings = window_readings > 0 ? window_readings : 1;

    for (uint8_t i = 0; i < bb3p_fs_num_streams; i++) {
        bb3p_fs_stream_t *stream = &bb3p_fs_streams[i];
        if (stream->state == BB3P_FS_STOPPED || stream->period_readings == 0) {
            continue;
        }

        uint32_t old_period_readings = stream->period_readings;
        bool raw = stream->raw;
        bb3p_fs_set_period(stream);
        // the windows are expected to be the same time at all the rates, so a
        // stream stays raw or not anyway, a window or bits stream needs whole
        // windows
        stream->raw = raw;
        if (!raw && stream->period_readings < bb3p_fs_window_readings) {
            stream->period_readings = bb3p_fs_window_readings;
            stream->period = (float)((double)stream->period_readings / bb3p_fs_readings_per_second);
        }

        if (stream->state != BB3P_FS_RUNNING) {
            // armed, starts with the new period
            continue;
        }

        if (raw) {
            // the samples from seq on are made of the readings at the new
            // rate, the one in progress is dropped and the ones before that
            // are not sent yet are lost (bb3p_fs_skip_lost)
            stream->base_seq += (seq - stream->start_seq) / old_period_readings;
            stream->start_seq = seq;
        } else {
            // the sample in progress continues with its readings at the new
            // rate, the average so far stays
            uint32_t readings = (uint32_t)(stream->readings * ratio + 0.5);
            if (readings >= stream->period_readings) {
                readings = stream->period_readings - 1;
            }
            if (stream->readings > 0) {
                stream->sum = stream->sum / stream->readings * readings;
            }
            stream->readings = readings;
            stream->start_seq = seq - readings;
            stream->base_seq = stream->write_seq;
        }
    }
}

// Adds the window of the readings [end_seq - num_readings, end_seq) to the
// window or bits stream: a sample is made each time the readings reach the
// stream period, a window that spans the end of the period is split between
// the two samples. The readings before the stream start are skipped.
static void bb3p_fs_push(uint8_t i, double value, bool bits, uint32_t num_readings, uint32_t end_seq) {
    bb3p_fs_handle_pulse();

    bb3p_fs_last_end_seq = end_seq;

    if (i >= bb3p_fs_num_streams) {
        return;
    }
    bb3p_fs_stream_t *stream = &bb3p_fs_streams[i];
    bb3p_fs_rebase(stream, end_seq);
    if (stream->state != BB3P_FS_RUNNING || stream->raw) {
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
        if (!bits) {
            stream->sum += value * n;
        }
        stream->readings += n;
        num_readings -= n;

        if (stream->readings == stream->period_readings) {
            // bits: the state at the end of the period
            stream->ring[stream->write_seq % BB3P_FS_RING_SIZE] = (float)(bits ? value : stream->sum / stream->readings);
            stream->write_seq++;
            stream->sum = 0;
            stream->readings = 0;
        }
    }
}

void bb3p_fs_push_window(uint8_t stream, float value, uint32_t num_readings, uint32_t end_seq) {
    bb3p_fs_push(stream, value, false, num_readings, end_seq);
}

void bb3p_fs_push_bits(uint8_t stream, uint8_t bits, uint32_t num_readings, uint32_t end_seq) {
    bb3p_fs_push(stream, bits, true, num_readings, end_seq);
}

////////////////////////////////////////////////////////////////////////////////

// Field header and samples header of a chunk of count samples of the stream
// from the sequence number seq, returns the position after them.
static uint8_t *bb3p_fs_put_chunk_header(uint8_t *p, const bb3p_fs_stream_t *stream, uint8_t format, uint32_t count, uint32_t seq, uint32_t samples_length) {
    uint16_t tag = BB3P_FIELD_TAG_FIELD_SAMPLES;
    uint32_t length = BB3P_FIELD_SAMPLES_HEADER_SIZE + samples_length;
    memcpy(p, &tag, sizeof(tag));
    memcpy(p + sizeof(tag), &length, sizeof(length));
    p += BB3P_FS_FIELD_HEADER_SIZE;

    uint16_t count16 = (uint16_t)count;
    memcpy(p, &stream->def.field_index, sizeof(uint16_t));
    p[2] = stream->generation;
    p[3] = format;
    p[4] = 0; // flags
    p[5] = 0; // reserved
    memcpy(p + 6, &count16, sizeof(count16));
    memcpy(p + 8, &seq, sizeof(seq));
    memcpy(p + 12, &stream->period, sizeof(float));
    return p + BB3P_FIELD_SAMPLES_HEADER_SIZE;
}

// The first reading of the next sample of the raw stream is not kept by the
// module any more, i.e. the link doesn't send the samples as fast as they are
// made: the stream continues after a margin (1/8 of the readings kept) past
// the oldest reading kept, so its readings are still kept while the frame is
// built (new readings come meanwhile). The samples before are lost, BB3+ sees
// the sequence number jump. Returns true if the samples were skipped.
static bool bb3p_fs_skip_lost(bb3p_fs_link_t *link, uint8_t i) {
    bb3p_fs_stream_t *stream = &bb3p_fs_streams[i];

    // the samples before the rate change not sent yet (bb3p_fs_change_rate)
    if ((int32_t)(link->read_seq[i] - stream->base_seq) < 0) {
        link->read_seq[i] = stream->base_seq;
        return true;
    }

    uint32_t k = stream->period_readings;
    uint32_t write_seq = bb3p_fs_raw->write_seq();
    uint32_t oldest_seq = bb3p_fs_raw->oldest_seq();

    uint32_t first = stream->start_seq + (link->read_seq[i] - stream->base_seq) * k;
    if ((int32_t)(first - oldest_seq) >= 0) {
        return false;
    }

    uint32_t readings = oldest_seq + (write_seq - oldest_seq) / 8 - stream->start_seq;
    if ((int32_t)readings < 0) {
        readings = 0;
    }
    link->read_seq[i] = stream->base_seq + (readings + k - 1) / k;
    return true;
}

// Number of the samples of the stream not sent over the link yet (and moves
// the link past the samples that are lost).
static uint32_t bb3p_fs_get_available(bb3p_fs_link_t *link, uint8_t i) {
    bb3p_fs_stream_t *stream = &bb3p_fs_streams[i];

    if (link->generation[i] != stream->generation) {
        link->generation[i] = stream->generation;
        link->read_seq[i] = 0;
    }

    if (stream->state != BB3P_FS_RUNNING) {
        return 0;
    }

    if (!stream->raw) {
        uint32_t available = stream->write_seq - link->read_seq[i];
        if ((int32_t)available < 0) {
            link->read_seq[i] = stream->write_seq;
            return 0;
        }
        if (available > BB3P_FS_RING_SIZE) {
            // the oldest samples are lost, BB3+ sees the sequence number jump
            link->read_seq[i] = stream->write_seq - BB3P_FS_RING_SIZE;
            available = BB3P_FS_RING_SIZE;
        }
        return available;
    }

    uint32_t k = stream->period_readings;
    uint32_t write_seq = bb3p_fs_raw->write_seq();
    bb3p_fs_rebase(stream, write_seq);

    bb3p_fs_skip_lost(link, i);

    uint32_t taken = write_seq - stream->start_seq;
    if ((int32_t)taken <= 0) {
        return 0;
    }
    uint32_t available = stream->base_seq + taken / k - link->read_seq[i];
    return (int32_t)available > 0 ? available : 0;
}

// One chunk of the window or bits samples.
static uint32_t bb3p_fs_put_ring_samples(bb3p_fs_link_t *link, uint8_t i, uint32_t available, uint8_t *frame, uint32_t pos, uint32_t end) {
    bb3p_fs_stream_t *stream = &bb3p_fs_streams[i];
    bool bits = stream->def.kind == BB3P_FS_BITS;
    uint32_t sample_size = bits ? 1 : sizeof(float);

    uint32_t header_size = BB3P_FS_FIELD_HEADER_SIZE + BB3P_FIELD_SAMPLES_HEADER_SIZE;
    if (pos + header_size + sample_size > end) {
        return pos;
    }
    uint32_t count = (end - pos - header_size) / sample_size;
    if (count > available) {
        count = available;
    }

    uint32_t seq = link->read_seq[i];
    uint8_t *p = bb3p_fs_put_chunk_header(frame + pos, stream, bits ? BB3P_SAMPLE_FORMAT_UINT8 : BB3P_SAMPLE_FORMAT_FLOAT, count, seq, count * sample_size);
    for (uint32_t j = 0; j < count; j++) {
        float value = stream->ring[(seq + j) % BB3P_FS_RING_SIZE];
        if (bits) {
            *p++ = (uint8_t)value;
        } else {
            memcpy(p, &value, sizeof(float));
            p += sizeof(float);
        }
    }

    link->read_seq[i] = seq + count;
    return (uint32_t)(p - frame);
}

// Float chunk of count raw samples from the reading first, each sample is the
// average of the values of its valid readings, NAN if there are none.
static uint32_t bb3p_fs_put_raw_float_samples(bb3p_fs_link_t *link, uint8_t i, uint32_t count, uint32_t first, uint8_t *frame, uint32_t pos, uint32_t end) {
    bb3p_fs_stream_t *stream = &bb3p_fs_streams[i];
    uint32_t k = stream->period_readings;

    uint32_t header_size = BB3P_FS_FIELD_HEADER_SIZE + BB3P_FIELD_SAMPLES_HEADER_SIZE;
    if (pos + header_size + sizeof(float) > end) {
        return pos;
    }
    uint32_t max_count = (end - pos - header_size) / sizeof(float);
    if (count > max_count) {
        count = max_count;
    }
    if (count > 0xFFFF) {
        count = 0xFFFF;
    }

    uint32_t seq = link->read_seq[i];
    uint8_t *p = bb3p_fs_put_chunk_header(frame + pos, stream, BB3P_SAMPLE_FORMAT_FLOAT, count, seq, count * sizeof(float));

    uint32_t reading = first;
    for (uint32_t j = 0; j < count; j++) {
        double sum = 0;
        uint32_t valid = 0;
        for (uint32_t m = 0; m < k; m++, reading++) {
            int32_t raw;
            if (bb3p_fs_raw->get_raw(stream->def.channel, reading, &raw)) {
                sum += bb3p_fs_raw->raw_to_value(stream->def.channel, reading, raw);
                valid++;
            }
        }
        float value = valid > 0 ? (float)(sum / valid) : NAN;
        memcpy(p, &value, sizeof(float));
        p += sizeof(float);
    }

    link->read_seq[i] = seq + count;
    return (uint32_t)(p - frame);
}

// One chunk of the raw samples, all with the transform of the first one. A
// sample that spans a change of the transform or has an invalid reading is
// sent alone as float, so is every sample if the transform is not linear.
// Nothing is put if the samples were lost meanwhile (bb3p_fs_skip_lost).
static uint32_t bb3p_fs_put_raw_samples(bb3p_fs_link_t *link, uint8_t i, uint32_t available, uint8_t *frame, uint32_t pos, uint32_t end) {
    if (bb3p_fs_skip_lost(link, i)) {
        return pos;
    }

    bb3p_fs_stream_t *stream = &bb3p_fs_streams[i];
    uint8_t channel = stream->def.channel;
    uint32_t k = stream->period_readings;
    uint32_t seq = link->read_seq[i];
    uint32_t first = stream->start_seq + (seq - stream->base_seq) * k;

    float offset, scale;
    uint32_t end_seq;
    bool has_end;
    if (!bb3p_fs_raw->get_transform(channel, first, &offset, &scale, &end_seq, &has_end)) {
        return bb3p_fs_put_raw_float_samples(link, i, available, first, frame, pos, end);
    }
    if (has_end) {
        // whole samples with this transform
        uint32_t n = (end_seq - first) / k;
        if (n == 0) {
            return bb3p_fs_put_raw_float_samples(link, i, 1, first, frame, pos, end);
        }
        if (available > n) {
            available = n;
        }
    }

    // the averages of more readings are i24
    uint8_t format = k == 1 ? bb3p_fs_one_reading_format : BB3P_SAMPLE_FORMAT_INT24;
    uint32_t sample_size = format == BB3P_SAMPLE_FORMAT_INT16 ? 2 : 3;
    uint32_t header_size = BB3P_FS_FIELD_HEADER_SIZE + BB3P_FIELD_SAMPLES_HEADER_SIZE + BB3P_FS_RAW_TRANSFORM_SIZE;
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

    // the samples first, the chunk ends before a sample with an invalid
    // reading
    uint8_t *p = frame + pos + header_size;
    uint32_t reading = first;
    uint32_t n;
    for (n = 0; n < count; n++) {
        int32_t sum = 0;
        uint32_t m;
        for (m = 0; m < k; m++) {
            int32_t raw;
            if (!bb3p_fs_raw->get_raw(channel, reading + m, &raw)) {
                break;
            }
            sum += raw;
        }
        if (m < k) {
            break;
        }
        reading += k;

        if (format == BB3P_SAMPLE_FORMAT_INT16) {
            // the top 16 bits of the reading
            int32_t value = (sum + 128) >> 8;
            if (value > INT16_MAX) {
                value = INT16_MAX;
            }
            int16_t value16 = (int16_t)value;
            memcpy(p, &value16, sizeof(value16));
            p += sizeof(value16);
        } else {
            int32_t avg = (sum >= 0 ? sum + (int32_t)(k / 2) : sum - (int32_t)(k / 2)) / (int32_t)k;
            p[0] = (uint8_t)avg;
            p[1] = (uint8_t)(avg >> 8);
            p[2] = (uint8_t)(avg >> 16);
            p += 3;
        }
    }

    if (n == 0) {
        return bb3p_fs_put_raw_float_samples(link, i, 1, first, frame, pos, end);
    }

    uint8_t *q = bb3p_fs_put_chunk_header(frame + pos, stream, format, n, seq, n * sample_size + BB3P_FS_RAW_TRANSFORM_SIZE);
    if (format == BB3P_SAMPLE_FORMAT_INT16) {
        scale *= 256.0f;
    }
    memcpy(q, &offset, sizeof(float));
    memcpy(q + sizeof(float), &scale, sizeof(float));

    link->read_seq[i] = seq + n;
    return (uint32_t)(p - frame);
}

uint32_t bb3p_fs_put_samples(bb3p_fs_link_t *link, uint8_t *frame, uint32_t pos, uint32_t frame_size) {
    bb3p_fs_handle_pulse();

    if (link->sync_pending) {
        uint32_t length = BB3P_FIELD_SYNC_HEADER_SIZE + link->sync_count * BB3P_FIELD_SYNC_ENTRY_SIZE;
        if (pos + BB3P_FS_FIELD_HEADER_SIZE + length <= frame_size) {
            uint8_t *p = frame + pos;
            uint16_t tag = BB3P_FIELD_TAG_FIELD_SYNC;
            memcpy(p, &tag, sizeof(tag));
            memcpy(p + sizeof(tag), &length, sizeof(length));
            p += BB3P_FS_FIELD_HEADER_SIZE;

            memcpy(p, &link->sync_seq, sizeof(uint32_t));
            p[4] = link->sync_count;
            p[5] = 0;
            p[6] = 0;
            p[7] = 0;
            p += BB3P_FIELD_SYNC_HEADER_SIZE;

            for (uint8_t j = 0; j < link->sync_count; j++) {
                const bb3p_fs_sync_entry_t *entry = &link->sync[j];
                memcpy(p, &entry->field_index, sizeof(uint16_t));
                p[2] = entry->generation;
                p[3] = entry->flags;
                memcpy(p + 4, &entry->seq, sizeof(uint32_t));
                memcpy(p + 8, &entry->fraction, sizeof(float));
                p += BB3P_FIELD_SYNC_ENTRY_SIZE;
            }

            pos += BB3P_FS_FIELD_HEADER_SIZE + length;
            link->sync_pending = false;
        }
    }

    uint32_t available[BB3P_FS_MAX_STREAMS];
    int num_with_samples = 0;
    for (uint8_t i = 0; i < bb3p_fs_num_streams; i++) {
        available[i] = bb3p_fs_get_available(link, i);
        if (available[i] > 0) {
            num_with_samples++;
        }
    }

    // each stream gets an equal part of the rest of the frame, the window and
    // bits streams (few samples) first, so the raw ones get what they leave,
    // a raw stream can need more than one chunk
    for (int n = 0; n < 2 * bb3p_fs_num_streams && num_with_samples > 0; n++) {
        uint8_t i = (uint8_t)(n % bb3p_fs_num_streams);
        if (available[i] == 0 || bb3p_fs_streams[i].raw != (n >= bb3p_fs_num_streams)) {
            continue;
        }

        uint32_t end = pos + (frame_size - pos) / num_with_samples;
        num_with_samples--;

        if (!bb3p_fs_streams[i].raw) {
            pos = bb3p_fs_put_ring_samples(link, i, available[i], frame, pos, end);
        } else {
            while (available[i] > 0) {
                uint32_t read_seq = link->read_seq[i];
                uint32_t new_pos = bb3p_fs_put_raw_samples(link, i, available[i], frame, pos, end);
                if (new_pos == pos) {
                    if (link->read_seq[i] == read_seq) {
                        // no space
                        break;
                    }
                    // lost samples skipped
                    available[i] = bb3p_fs_get_available(link, i);
                    continue;
                }
                pos = new_pos;
                available[i] -= link->read_seq[i] - read_seq;
            }
        }
    }

    return pos;
}
