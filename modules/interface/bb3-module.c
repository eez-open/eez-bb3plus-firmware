// Module runtime, see bb3-module.h: the module side of the protocol with BB3+.
// Compiled by including it at the end of one module source file, after
// module_fields.h, module_scpi.h and bb3-module.h, with the options below.
//
// BB3+ compiles only the function generator waveforms, by including this file
// with BB3_WAVEFORM_ONLY defined.

#include <math.h>
#include <string.h>

#ifdef BB3_WAVEFORM_ONLY
#include "bb3-module.h"
#endif

////////////////////////////////////////////////////////////////////////////////
// Function generator waveforms

#define BB3_PI_F 3.14159265358979f

static bool bb3_waveform_is_rectified(uint8_t waveform) {
    return waveform == BB3_WAVEFORM_HALF_RECTIFIED || waveform == BB3_WAVEFORM_FULL_RECTIFIED;
}

// The phase is a 32-bit number, its whole range is one period. It wraps around
// by itself, so it stays exact however long the waveform runs.
#define BB3_PHASE_RANGE 4294967296.0f

// periods: a whole number of periods is 0
static uint32_t bb3_phase_from_periods(float periods) {
    periods -= floorf(periods);
    float phase = periods * BB3_PHASE_RANGE + 0.5f;
    // a value just below a whole number rounds up to the whole period
    return phase < BB3_PHASE_RANGE ? (uint32_t)phase : 0;
}

// -1 .. 1, the rectified ones 0 .. 2, 0 for DC
static float bb3_waveform_shape(uint8_t waveform, uint32_t phase, float duty) {
    // 0 .. 1 is one period. 24 bits are exact in a float, so p stays below 1.
    float p = (float)(phase >> 8) * (1.0f / 16777216.0f);

    switch (waveform) {
    case BB3_WAVEFORM_SINE:
        return sinf(2.0f * BB3_PI_F * p);
    case BB3_WAVEFORM_HALF_RECTIFIED:
        return p < 0.5f ? 2.0f * sinf(2.0f * BB3_PI_F * p) : 0.0f;
    case BB3_WAVEFORM_FULL_RECTIFIED:
        return 2.0f * sinf(BB3_PI_F * p);
    case BB3_WAVEFORM_TRIANGLE:
        if (p < 0.25f) {
            return 4.0f * p;
        }
        if (p < 0.75f) {
            return 2.0f - 4.0f * p;
        }
        return 4.0f * p - 4.0f;
    case BB3_WAVEFORM_SQUARE:
        return p < 0.5f ? 1.0f : -1.0f;
    case BB3_WAVEFORM_PULSE:
        return 100.0f * p < duty ? 1.0f : -1.0f;
    case BB3_WAVEFORM_SAWTOOTH:
        return -1.0f + 2.0f * p;
    default:
        return 0.0f;
    }
}

void bb3_waveform_init(bb3_waveform_t *waveform, const bb3_waveform_params_t *params, float sample_rate) {
    waveform->sample_rate = sample_rate;
    bb3_waveform_update(waveform, params);
}

void bb3_waveform_update(bb3_waveform_t *waveform, const bb3_waveform_params_t *params) {
    waveform->params = *params;
    waveform->start_phase = bb3_phase_from_periods(params->phase_shift / 360.0f);
    waveform->phase_step = bb3_phase_from_periods(params->frequency / waveform->sample_rate);
}

float bb3_waveform_get_value(const bb3_waveform_t *waveform, uint32_t n) {
    const bb3_waveform_params_t *params = &waveform->params;
    if (params->waveform == BB3_WAVEFORM_DC) {
        return params->amplitude;
    }
    uint32_t phase = waveform->start_phase + n * waveform->phase_step;
    return params->offset + params->amplitude * bb3_waveform_shape(params->waveform, phase, params->duty) / 2.0f;
}

void bb3_waveform_get_range(const bb3_waveform_params_t *params, float *min, float *max) {
    if (params->waveform == BB3_WAVEFORM_DC) {
        *min = params->amplitude;
        *max = params->amplitude;
    } else if (bb3_waveform_is_rectified(params->waveform)) {
        *min = params->offset;
        *max = params->offset + params->amplitude;
    } else {
        *min = params->offset - params->amplitude / 2.0f;
        *max = params->offset + params->amplitude / 2.0f;
    }
}

void bb3_waveform_set_range(bb3_waveform_params_t *params, float min, float max) {
    if (params->waveform == BB3_WAVEFORM_DC) {
        params->amplitude = (min + max) / 2.0f;
        params->offset = 0;
    } else {
        params->amplitude = max - min;
        params->offset = bb3_waveform_is_rectified(params->waveform) ? min : (min + max) / 2.0f;
    }
}

bool bb3_waveform_is_in_range(const bb3_waveform_params_t *params, float min, float max) {
    float tolerance = 1e-6f * fmaxf(1.0f, fmaxf(fabsf(min), fabsf(max)));
    float low, high;
    bb3_waveform_get_range(params, &low, &high);
    return low >= min - tolerance && high <= max + tolerance;
}

void bb3_waveform_set_shape(bb3_waveform_params_t *params, uint8_t waveform) {
    uint8_t old_waveform = params->waveform;

    float min, max;
    bb3_waveform_get_range(params, &min, &max);
    params->waveform = waveform;

    // the same parameters between two rectified or two other shapes
    if (waveform == old_waveform || (
        old_waveform != BB3_WAVEFORM_DC && waveform != BB3_WAVEFORM_DC &&
        bb3_waveform_is_rectified(old_waveform) == bb3_waveform_is_rectified(waveform)
    )) {
        return;
    }

    if (old_waveform == BB3_WAVEFORM_DC) {
        // the range from 0 to the level
        if (max > 0) {
            min = 0;
        } else {
            max = 0;
        }
    }

    bb3_waveform_set_range(params, min, max);
}

#ifndef BB3_WAVEFORM_ONLY

#ifndef BB3_LINK_DEFINED
#error "include module_fields.h (generated by EEZ Studio) and then bb3-module.h before bb3-module.c"
#endif

// no SCPI commands: the module has no module_scpi.h
#ifndef BB3_LINK_WITHOUT_SCPI
#ifndef MODULE_SCPI_H
#error "include module_scpi.h (generated by EEZ Studio) before bb3-module.c, or define BB3_LINK_WITHOUT_SCPI"
#endif
#endif

// the fields are compared with the values sent before at most this often,
// 0: for every frame
#ifndef BB3_FIELDS_SCAN_PERIOD_MS
#define BB3_FIELDS_SCAN_PERIOD_MS 0
#endif

// fields sent in each frame besides the changed ones
#ifndef BB3_FIELDS_ROUND_ROBIN
#define BB3_FIELDS_ROUND_ROBIN 2
#endif

// BB3_MAX_STREAMS, in bb3-module.h: the streams are compiled if it is > 0

// window and bits samples of each stream not sent yet, if a link falls further
// behind the oldest are lost (sequence number jump)
#ifndef BB3_STREAMS_RING_SIZE
#define BB3_STREAMS_RING_SIZE 64
#endif

// the number of the module channels, the status is compiled if it is > 0
#ifndef BB3_STATUS_NUM_CHANNELS
#define BB3_STATUS_NUM_CHANNELS 0
#endif

// events kept until BB3+ reads them, more are dropped
#ifndef BB3_STATUS_EVENT_QUEUE_SIZE
#define BB3_STATUS_EVENT_QUEUE_SIZE 8
#endif

static const bb3_link_callbacks_t *bb3_callbacks;
static const uint8_t *bb3_assets;
static uint32_t bb3_assets_size;

// bb3_request_sync called, SYNC_REQUEST not sent yet
static bool bb3_sync_requested;

// from bb3_set_adc_sps_rate
static bool bb3_adc_sps_rate_set;
static uint32_t bb3_adc_sps_rate;

// Frame being built
typedef struct {
    uint8_t *buffer;
    uint32_t size;
    uint32_t pos;
} bb3_writer_t;

// Puts a field in the frame, false (the field is dropped) if it doesn't fit.
static bool bb3_put_field(bb3_writer_t *writer, uint16_t tag, const void *value, uint32_t value_length) {
    if (writer->pos + BB3_FIELD_HEADER_SIZE + value_length > writer->size) {
        return false;
    }

    uint8_t *p = writer->buffer + writer->pos;
    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &value_length, sizeof(value_length));
    p += sizeof(value_length);
    if (value_length > 0) {
        memcpy(p, value, value_length);
    }

    writer->pos += BB3_FIELD_HEADER_SIZE + value_length;
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// Module fields

// Values of the fields as last compared (and sent), their versions
// (incremented when the value changes, never 0 after the first comparison):
// each link sends the fields whose version it didn't send yet.
static module_fields_t bb3_last_fields;
static uint8_t bb3_field_versions[MODULE_NUM_FIELDS > 0 ? MODULE_NUM_FIELDS : 1];
// when the fields with an update period were last compared
static uint32_t bb3_field_update_ms[MODULE_NUM_FIELDS > 0 ? MODULE_NUM_FIELDS : 1];

static uint8_t *bb3_field_ptr(uint16_t index) {
    return (uint8_t *)&module_fields + module_field_defs[index].offset;
}

static uint8_t *bb3_last_field_ptr(uint16_t index) {
    return (uint8_t *)&bb3_last_fields + module_field_defs[index].offset;
}

static void bb3_bump_field_version(uint16_t index) {
    if (++bb3_field_versions[index] == 0) {
        bb3_field_versions[index] = 1;
    }
}

void bb3_field_resend(uint16_t index) {
    if (index < MODULE_NUM_FIELDS) {
        bb3_bump_field_version(index);
    }
}

double bb3_field_to_double(const bb3_field_def_t *def, const bb3_field_value_t *value) {
    switch (def->type) {
    case BB3_FIELD_TYPE_BOOL: return value->b ? 1 : 0;
    case BB3_FIELD_TYPE_INT8: return value->i8;
    case BB3_FIELD_TYPE_UINT8: return value->u8;
    case BB3_FIELD_TYPE_INT16: return value->i16;
    case BB3_FIELD_TYPE_UINT16: return value->u16;
    case BB3_FIELD_TYPE_INT32: return value->i32;
    case BB3_FIELD_TYPE_UINT32: return value->u32;
    case BB3_FIELD_TYPE_INT64: return (double)value->i64;
    case BB3_FIELD_TYPE_UINT64: return (double)value->u64;
    case BB3_FIELD_TYPE_FLOAT: return value->f;
    case BB3_FIELD_TYPE_DOUBLE: return value->d;
    }
    return 0;
}

int64_t bb3_field_to_int64(const bb3_field_def_t *def, const bb3_field_value_t *value) {
    switch (def->type) {
    case BB3_FIELD_TYPE_BOOL: return value->b ? 1 : 0;
    case BB3_FIELD_TYPE_INT8: return value->i8;
    case BB3_FIELD_TYPE_UINT8: return value->u8;
    case BB3_FIELD_TYPE_INT16: return value->i16;
    case BB3_FIELD_TYPE_UINT16: return value->u16;
    case BB3_FIELD_TYPE_INT32: return value->i32;
    case BB3_FIELD_TYPE_UINT32: return value->u32;
    case BB3_FIELD_TYPE_INT64: return value->i64;
    case BB3_FIELD_TYPE_UINT64: return (int64_t)value->u64;
    case BB3_FIELD_TYPE_FLOAT: return (int64_t)value->f;
    case BB3_FIELD_TYPE_DOUBLE: return (int64_t)value->d;
    }
    return 0;
}

#define BB3_CLAMP_FIELD(member) \
    do { \
        if ((def->flags & BB3_FIELD_FLAG_HAS_MIN) && value->member < def->min.member) { \
            value->member = def->min.member; \
        } \
        if ((def->flags & BB3_FIELD_FLAG_HAS_MAX) && value->member > def->max.member) { \
            value->member = def->max.member; \
        } \
    } while (0)

// Clamps the value to the declared range, false if it is not a number
static bool bb3_clamp_field(const bb3_field_def_t *def, bb3_field_value_t *value) {
    switch (def->type) {
    case BB3_FIELD_TYPE_BOOL: break;
    case BB3_FIELD_TYPE_INT8: BB3_CLAMP_FIELD(i8); break;
    case BB3_FIELD_TYPE_UINT8: BB3_CLAMP_FIELD(u8); break;
    case BB3_FIELD_TYPE_INT16: BB3_CLAMP_FIELD(i16); break;
    case BB3_FIELD_TYPE_UINT16: BB3_CLAMP_FIELD(u16); break;
    case BB3_FIELD_TYPE_INT32: BB3_CLAMP_FIELD(i32); break;
    case BB3_FIELD_TYPE_UINT32: BB3_CLAMP_FIELD(u32); break;
    case BB3_FIELD_TYPE_INT64: BB3_CLAMP_FIELD(i64); break;
    case BB3_FIELD_TYPE_UINT64: BB3_CLAMP_FIELD(u64); break;
    case BB3_FIELD_TYPE_FLOAT:
        if (isnan(value->f)) {
            return false;
        }
        BB3_CLAMP_FIELD(f);
        break;
    case BB3_FIELD_TYPE_DOUBLE:
        if (isnan(value->d)) {
            return false;
        }
        BB3_CLAMP_FIELD(d);
        break;
    }
    return true;
}

// A module field received from BB3+
static void bb3_on_module_field(uint16_t tag, const uint8_t *received, uint32_t length) {
    uint16_t index = (uint16_t)(tag - BB3_MODULE_FIELD_TAG_START);
    if (index >= MODULE_NUM_FIELDS) {
        return;
    }
    const bb3_field_def_t *def = &module_field_defs[index];
    if (def->direction == BB3_FIELD_DIRECTION_OUTPUT || length != def->size) {
        return;
    }

    // the members of the union start at its address
    bb3_field_value_t value;
    memset(&value, 0, sizeof(value));
    memcpy(&value, received, def->size);

    bool store = bb3_clamp_field(def, &value);
    if (store && bb3_callbacks->on_field_set) {
        store = bb3_callbacks->on_field_set(index, &value);
    }

    uint8_t *p = bb3_field_ptr(index);
    if (store) {
        memcpy(p, &value, def->size);
    }

    // the BB3+ copy differs from the module value: send it back
    if (memcmp(p, received, def->size) != 0) {
        bb3_bump_field_version(index);
    }
}

// Compares the fields with the values sent before
static void bb3_update_fields(void) {
    uint32_t now = bb3_callbacks->tick_ms();

#if BB3_FIELDS_SCAN_PERIOD_MS > 0
    static bool scanned;
    static uint32_t scan_ms;
    if (scanned && now - scan_ms < BB3_FIELDS_SCAN_PERIOD_MS) {
        return;
    }
    scanned = true;
    scan_ms = now;
#endif

    if (bb3_callbacks->update_fields) {
        bb3_callbacks->update_fields();
    }

    for (uint16_t i = 0; i < MODULE_NUM_FIELDS; i++) {
        const bb3_field_def_t *def = &module_field_defs[i];
        bool first = bb3_field_versions[i] == 0;
        if (!first && def->update_period_ms != 0 && now - bb3_field_update_ms[i] < def->update_period_ms) {
            continue;
        }
        bb3_field_update_ms[i] = now;

        uint8_t *p = bb3_field_ptr(i);
        uint8_t *last = bb3_last_field_ptr(i);
        if (first || memcmp(p, last, def->size) != 0) {
            memcpy(last, p, def->size);
            bb3_bump_field_version(i);
        }
    }
}

// Puts the changed module fields and BB3_FIELDS_ROUND_ROBIN others, as many
// as fit in the frame.
static void bb3_put_module_fields(bb3_writer_t *writer, bb3_link_t *link) {
    bb3_update_fields();

    for (uint16_t i = 0; i < MODULE_NUM_FIELDS; i++) {
        if (link->field_versions[i] != bb3_field_versions[i]) {
            if (!bb3_put_field(writer, BB3_MODULE_FIELD_TAG(i), bb3_last_field_ptr(i), module_field_defs[i].size)) {
                return;
            }
            link->field_versions[i] = bb3_field_versions[i];
        }
    }

#if MODULE_NUM_FIELDS > 0
    for (int n = 0; n < BB3_FIELDS_ROUND_ROBIN; n++) {
        uint16_t i = (uint16_t)(link->field_round_robin % MODULE_NUM_FIELDS);
        if (!bb3_put_field(writer, BB3_MODULE_FIELD_TAG(i), bb3_last_field_ptr(i), module_field_defs[i].size)) {
            return;
        }
        link->field_versions[i] = bb3_field_versions[i];
        link->field_round_robin = (uint16_t)((i + 1) % MODULE_NUM_FIELDS);
    }
#endif
}

////////////////////////////////////////////////////////////////////////////////
// Field sample streams

#if BB3_MAX_STREAMS > 0

// raw formats: f32 offset, f32 scale after the samples header
#define BB3_STREAMS_RAW_TRANSFORM_SIZE (2 * sizeof(float))

enum {
    BB3_STREAMS_STOPPED,
    // FIELD_STREAM with BB3_FIELD_STREAM_FLAG_START_ON_SYNC, waits for
    // the pulse after the next SYNC field (sync_seen)
    BB3_STREAMS_ARMED,
    BB3_STREAMS_RUNNING
};

typedef struct {
    bb3_stream_def_t def;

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

    // reading the sample base_seq starts at (BB3_STREAMS_RUNNING), moved
    // forward from time to time (bb3_streams_rebase), so the readings since it
    // fit in int32_t
    uint32_t start_seq;
    uint32_t base_seq;

    // window and bits samples: the sample being made, sum of value * readings
    // and the readings, and the sequence number of the next sample, the
    // samples not sent yet are in the ring at seq % BB3_STREAMS_RING_SIZE
    double sum;
    uint32_t readings;
    uint32_t write_seq;
    float ring[BB3_STREAMS_RING_SIZE];
} bb3_stream_t;

static bb3_stream_t bb3_streams[BB3_MAX_STREAMS];
static uint8_t bb3_num_streams;

static const bb3_streams_raw_t *bb3_streams_raw;
static double bb3_streams_readings_per_second;
static uint32_t bb3_streams_window_readings;
static uint8_t bb3_streams_one_reading_format;

// end of the last pushed window, the readings taken so far if the module has
// no raw readings
static uint32_t bb3_streams_last_end_seq;

// The link the last SYNC field was received over (NULL after its pulse)
// and its sequence number.
static bb3_streams_link_t *bb3_streams_sync_link;
static uint32_t bb3_streams_sync_link_seq;

// Sync pulse not handled yet (bb3_streams_handle_pulse) and the reading at it
static volatile bool bb3_streams_pulse_pending;
static volatile uint32_t bb3_streams_pulse_seq;
static volatile float bb3_streams_pulse_fraction;

void bb3_streams_init(const bb3_stream_def_t *defs, uint8_t num_streams, const bb3_streams_raw_t *raw, double readings_per_second, uint32_t window_readings) {
    memset(bb3_streams, 0, sizeof(bb3_streams));
    if (num_streams > BB3_MAX_STREAMS) {
        num_streams = BB3_MAX_STREAMS;
    }
    for (uint8_t i = 0; i < num_streams; i++) {
        bb3_streams[i].def = defs[i];
    }
    bb3_num_streams = num_streams;

    bb3_streams_raw = raw;
    bb3_streams_readings_per_second = readings_per_second;
    bb3_streams_window_readings = window_readings > 0 ? window_readings : 1;
    bb3_streams_one_reading_format = raw ? raw->one_reading_format : BB3_SAMPLE_FORMAT_INT24;

    bb3_streams_last_end_seq = 0;
    bb3_streams_sync_link = NULL;
    bb3_streams_pulse_pending = false;
}

static uint32_t bb3_streams_write_seq(void) {
    return bb3_streams_raw ? bb3_streams_raw->write_seq() : bb3_streams_last_end_seq;
}

void bb3_streams_set_readings_per_second(double readings_per_second) {
    bb3_streams_readings_per_second = readings_per_second;
}

void bb3_streams_set_one_reading_format(uint8_t format) {
    bb3_streams_one_reading_format = format;
}

// The period of the stream in the readings at the current rate, from the
// period asked for: rounded to the readings, the raw streams can be as fast
// as the readings, the others at least a window.
static void bb3_streams_set_period(bb3_stream_t *stream) {
    uint32_t min_period_readings = stream->def.kind == BB3_STREAMS_RAW && bb3_streams_raw ? 1 : bb3_streams_window_readings;
    double period_readings = (double)stream->requested_period * bb3_streams_readings_per_second + 0.5;
    if (period_readings < min_period_readings) {
        period_readings = min_period_readings;
    } else if (period_readings > (1U << 29)) {
        period_readings = (1U << 29);
    }
    stream->period_readings = (uint32_t)period_readings;
    stream->period = (float)((double)stream->period_readings / bb3_streams_readings_per_second);
    // shorter than a window in time, not in the rounded readings: at a low
    // rate the window can be one reading, a shorter period is then that one
    // reading until the module changes the rate for it (bb3_streams_change_rate
    // keeps the stream raw)
    stream->raw = stream->def.kind == BB3_STREAMS_RAW && bb3_streams_raw &&
        (double)stream->requested_period * bb3_streams_readings_per_second < bb3_streams_window_readings;
}

float bb3_streams_get_min_raw_period(void) {
    float min_period = 0;
    for (uint8_t i = 0; i < bb3_num_streams; i++) {
        const bb3_stream_t *stream = &bb3_streams[i];
        if (stream->def.kind == BB3_STREAMS_RAW && stream->state != BB3_STREAMS_STOPPED && stream->requested_period > 0 &&
            (min_period == 0 || stream->requested_period < min_period)) {
            min_period = stream->requested_period;
        }
    }
    return min_period;
}

static void bb3_streams_start(bb3_stream_t *stream, uint32_t seq) {
    stream->state = BB3_STREAMS_RUNNING;
    stream->start_seq = seq;
    stream->base_seq = 0;
    stream->sum = 0;
    stream->readings = 0;
    stream->write_seq = 0;
}

// Keeps the readings since start_seq below 2^30 (2.3 hours at 128 kSPS), by
// whole samples.
static void bb3_streams_rebase(bb3_stream_t *stream, uint32_t seq) {
    if (stream->state != BB3_STREAMS_RUNNING || (int32_t)(seq - stream->start_seq) < (1 << 30)) {
        return;
    }
    uint32_t n = (1U << 29) / stream->period_readings;
    stream->start_seq += n * stream->period_readings;
    stream->base_seq += n;
}

// The sync pulse: the armed streams start at it and the positions of the
// streams at it go to the link that got the SYNC field. Called before the
// streams change, so the positions are of the streams as they were at the
// pulse.
static void bb3_streams_handle_pulse(void) {
    if (!bb3_streams_pulse_pending) {
        return;
    }
    uint32_t seq = bb3_streams_pulse_seq;
    float fraction = bb3_streams_pulse_fraction;
    bb3_streams_pulse_pending = false;

    bb3_streams_link_t *link = bb3_streams_sync_link;
    if (!link) {
        // Sync of the other modules
        return;
    }
    bb3_streams_sync_link = NULL;

    link->sync_seq = bb3_streams_sync_link_seq;
    link->sync_count = 0;

    for (uint8_t i = 0; i < bb3_num_streams; i++) {
        bb3_stream_t *stream = &bb3_streams[i];
        bb3_streams_sync_entry_t *entry = &link->sync[link->sync_count];

        if (stream->state == BB3_STREAMS_ARMED && stream->sync_seen) {
            // the reading in progress is the first one of the first sample
            bb3_streams_start(stream, seq);
            entry->seq = 0;
            entry->fraction = fraction / stream->period_readings;
            entry->flags = BB3_FIELD_SYNC_FLAG_STARTED;
        } else if (stream->state == BB3_STREAMS_RUNNING) {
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

// BB3_FIELD_TAG_FIELD_STREAM received from BB3+
static void bb3_streams_on_stream_field(const uint8_t *value, uint32_t length) {
    // u16 field index, u8 generation, u8 flags, f32 period
    if (length != 2 * sizeof(uint16_t) + sizeof(float)) {
        return;
    }

    bb3_streams_handle_pulse();

    uint16_t field_index;
    float period;
    memcpy(&field_index, value, sizeof(field_index));
    uint8_t flags = value[3];
    memcpy(&period, value + 4, sizeof(period));

    for (uint8_t i = 0; i < bb3_num_streams; i++) {
        bb3_stream_t *stream = &bb3_streams[i];
        if (stream->def.field_index != field_index) {
            continue;
        }

        // restart: the samples not sent yet are dropped, the links see the
        // new generation and start from sequence number 0
        stream->generation = value[2];
        stream->state = BB3_STREAMS_STOPPED;
        stream->sum = 0;
        stream->readings = 0;
        stream->write_seq = 0;

        if (!(period > 0) || !(bb3_streams_readings_per_second > 0)) {
            stream->period_readings = 0;
            stream->period = 0;
            stream->requested_period = 0;
            return;
        }

        stream->requested_period = period;
        bb3_streams_set_period(stream);

        if (flags & BB3_FIELD_STREAM_FLAG_START_ON_SYNC) {
            stream->state = BB3_STREAMS_ARMED;
            stream->sync_seen = false;
        } else {
            bb3_streams_start(stream, bb3_streams_write_seq());
        }
        return;
    }
}

// BB3_FIELD_TAG_SYNC received over the link: the next sync pulse belongs to it
static void bb3_streams_on_sync_field(bb3_streams_link_t *link, uint32_t seq) {
    // the pulse of the previous SYNC is always before this one
    bb3_streams_handle_pulse();

    bb3_streams_sync_link = link;
    bb3_streams_sync_link_seq = seq;

    for (uint8_t i = 0; i < bb3_num_streams; i++) {
        if (bb3_streams[i].state == BB3_STREAMS_ARMED) {
            bb3_streams[i].sync_seen = true;
        }
    }
}

void bb3_streams_on_sync_pulse(uint32_t seq, float fraction) {
    bb3_streams_pulse_seq = seq;
    bb3_streams_pulse_fraction = fraction >= 0 && fraction < 1.0f ? fraction : 0;
    bb3_streams_pulse_pending = true;
}

void bb3_streams_change_rate(double readings_per_second, uint32_t window_readings, uint32_t seq) {
    // the positions at the pulse before the change are by the old rate
    bb3_streams_handle_pulse();

    if (!(readings_per_second > 0) || !(bb3_streams_readings_per_second > 0)) {
        return;
    }
    double ratio = readings_per_second / bb3_streams_readings_per_second;
    bb3_streams_readings_per_second = readings_per_second;
    bb3_streams_window_readings = window_readings > 0 ? window_readings : 1;

    for (uint8_t i = 0; i < bb3_num_streams; i++) {
        bb3_stream_t *stream = &bb3_streams[i];
        if (stream->state == BB3_STREAMS_STOPPED || stream->period_readings == 0) {
            continue;
        }

        uint32_t old_period_readings = stream->period_readings;
        bool raw = stream->raw;
        bb3_streams_set_period(stream);
        // the windows are expected to be the same time at all the rates, so a
        // stream stays raw or not anyway, a window or bits stream needs whole
        // windows
        stream->raw = raw;
        if (!raw && stream->period_readings < bb3_streams_window_readings) {
            stream->period_readings = bb3_streams_window_readings;
            stream->period = (float)((double)stream->period_readings / bb3_streams_readings_per_second);
        }

        if (stream->state != BB3_STREAMS_RUNNING) {
            // armed, starts with the new period
            continue;
        }

        if (raw) {
            // the samples from seq on are made of the readings at the new
            // rate, the one in progress is dropped and the ones before that
            // are not sent yet are lost (bb3_streams_skip_lost)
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
static void bb3_streams_push(uint8_t i, double value, bool bits, uint32_t num_readings, uint32_t end_seq) {
    bb3_streams_handle_pulse();

    bb3_streams_last_end_seq = end_seq;

    if (i >= bb3_num_streams) {
        return;
    }
    bb3_stream_t *stream = &bb3_streams[i];
    bb3_streams_rebase(stream, end_seq);
    if (stream->state != BB3_STREAMS_RUNNING || stream->raw) {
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
            stream->ring[stream->write_seq % BB3_STREAMS_RING_SIZE] = (float)(bits ? value : stream->sum / stream->readings);
            stream->write_seq++;
            stream->sum = 0;
            stream->readings = 0;
        }
    }
}

void bb3_streams_push_window(uint8_t stream, float value, uint32_t num_readings, uint32_t end_seq) {
    bb3_streams_push(stream, value, false, num_readings, end_seq);
}

void bb3_streams_push_bits(uint8_t stream, uint8_t bits, uint32_t num_readings, uint32_t end_seq) {
    bb3_streams_push(stream, bits, true, num_readings, end_seq);
}

// Field header and samples header of a chunk of count samples of the stream
// from the sequence number seq, returns the position after them.
static uint8_t *bb3_streams_put_chunk_header(uint8_t *p, const bb3_stream_t *stream, uint8_t format, uint32_t count, uint32_t seq, uint32_t samples_length) {
    uint16_t tag = BB3_FIELD_TAG_FIELD_SAMPLES;
    uint32_t length = BB3_FIELD_SAMPLES_HEADER_SIZE + samples_length;
    memcpy(p, &tag, sizeof(tag));
    memcpy(p + sizeof(tag), &length, sizeof(length));
    p += BB3_FIELD_HEADER_SIZE;

    uint16_t count16 = (uint16_t)count;
    memcpy(p, &stream->def.field_index, sizeof(uint16_t));
    p[2] = stream->generation;
    p[3] = format;
    p[4] = 0; // flags
    p[5] = 0; // reserved
    memcpy(p + 6, &count16, sizeof(count16));
    memcpy(p + 8, &seq, sizeof(seq));
    memcpy(p + 12, &stream->period, sizeof(float));
    return p + BB3_FIELD_SAMPLES_HEADER_SIZE;
}

// The link is too slow, the module doesn't keep the first reading of the next
// sample of the raw stream any more: the stream continues 1/8 of the readings
// kept past the oldest one, so its readings stay kept while the frame is built.
// The samples before are lost (sequence number jump). Returns true if the
// samples were skipped.
static bool bb3_streams_skip_lost(bb3_streams_link_t *link, uint8_t i) {
    bb3_stream_t *stream = &bb3_streams[i];

    // the samples before the rate change not sent yet (bb3_streams_change_rate)
    if ((int32_t)(link->read_seq[i] - stream->base_seq) < 0) {
        link->read_seq[i] = stream->base_seq;
        return true;
    }

    uint32_t k = stream->period_readings;
    uint32_t write_seq = bb3_streams_raw->write_seq();
    uint32_t oldest_seq = bb3_streams_raw->oldest_seq();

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
static uint32_t bb3_streams_get_available(bb3_streams_link_t *link, uint8_t i) {
    bb3_stream_t *stream = &bb3_streams[i];

    if (link->generation[i] != stream->generation) {
        link->generation[i] = stream->generation;
        link->read_seq[i] = 0;
    }

    if (stream->state != BB3_STREAMS_RUNNING) {
        return 0;
    }

    if (!stream->raw) {
        uint32_t available = stream->write_seq - link->read_seq[i];
        if ((int32_t)available < 0) {
            link->read_seq[i] = stream->write_seq;
            return 0;
        }
        if (available > BB3_STREAMS_RING_SIZE) {
            // the oldest samples are lost, BB3+ sees the sequence number jump
            link->read_seq[i] = stream->write_seq - BB3_STREAMS_RING_SIZE;
            available = BB3_STREAMS_RING_SIZE;
        }
        return available;
    }

    uint32_t k = stream->period_readings;
    uint32_t write_seq = bb3_streams_raw->write_seq();
    bb3_streams_rebase(stream, write_seq);

    bb3_streams_skip_lost(link, i);

    uint32_t taken = write_seq - stream->start_seq;
    if ((int32_t)taken <= 0) {
        return 0;
    }
    uint32_t available = stream->base_seq + taken / k - link->read_seq[i];
    return (int32_t)available > 0 ? available : 0;
}

// One chunk of the window or bits samples.
static uint32_t bb3_streams_put_ring_samples(bb3_streams_link_t *link, uint8_t i, uint32_t available, uint8_t *frame, uint32_t pos, uint32_t end) {
    bb3_stream_t *stream = &bb3_streams[i];
    bool bits = stream->def.kind == BB3_STREAMS_BITS;
    uint32_t sample_size = bits ? 1 : sizeof(float);

    uint32_t header_size = BB3_FIELD_HEADER_SIZE + BB3_FIELD_SAMPLES_HEADER_SIZE;
    if (pos + header_size + sample_size > end) {
        return pos;
    }
    uint32_t count = (end - pos - header_size) / sample_size;
    if (count > available) {
        count = available;
    }

    uint32_t seq = link->read_seq[i];
    uint8_t *p = bb3_streams_put_chunk_header(frame + pos, stream, bits ? BB3_SAMPLE_FORMAT_UINT8 : BB3_SAMPLE_FORMAT_FLOAT, count, seq, count * sample_size);
    for (uint32_t j = 0; j < count; j++) {
        float value = stream->ring[(seq + j) % BB3_STREAMS_RING_SIZE];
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
static uint32_t bb3_streams_put_raw_float_samples(bb3_streams_link_t *link, uint8_t i, uint32_t count, uint32_t first, uint8_t *frame, uint32_t pos, uint32_t end) {
    bb3_stream_t *stream = &bb3_streams[i];
    uint32_t k = stream->period_readings;

    uint32_t header_size = BB3_FIELD_HEADER_SIZE + BB3_FIELD_SAMPLES_HEADER_SIZE;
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
    uint8_t *p = bb3_streams_put_chunk_header(frame + pos, stream, BB3_SAMPLE_FORMAT_FLOAT, count, seq, count * sizeof(float));

    uint32_t reading = first;
    for (uint32_t j = 0; j < count; j++) {
        double sum = 0;
        uint32_t valid = 0;
        for (uint32_t m = 0; m < k; m++, reading++) {
            int32_t raw;
            if (bb3_streams_raw->get_raw(stream->def.channel, reading, &raw)) {
                sum += bb3_streams_raw->raw_to_value(stream->def.channel, reading, raw);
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
// Nothing is put if the samples were lost meanwhile (bb3_streams_skip_lost).
static uint32_t bb3_streams_put_raw_samples(bb3_streams_link_t *link, uint8_t i, uint32_t available, uint8_t *frame, uint32_t pos, uint32_t end) {
    if (bb3_streams_skip_lost(link, i)) {
        return pos;
    }

    bb3_stream_t *stream = &bb3_streams[i];
    uint8_t channel = stream->def.channel;
    uint32_t k = stream->period_readings;
    uint32_t seq = link->read_seq[i];
    uint32_t first = stream->start_seq + (seq - stream->base_seq) * k;

    float offset, scale;
    uint32_t end_seq;
    bool has_end;
    if (!bb3_streams_raw->get_transform(channel, first, &offset, &scale, &end_seq, &has_end)) {
        return bb3_streams_put_raw_float_samples(link, i, available, first, frame, pos, end);
    }
    if (has_end) {
        // whole samples with this transform
        uint32_t n = (end_seq - first) / k;
        if (n == 0) {
            return bb3_streams_put_raw_float_samples(link, i, 1, first, frame, pos, end);
        }
        if (available > n) {
            available = n;
        }
    }

    // the averages of more readings are i24
    uint8_t format = k == 1 ? bb3_streams_one_reading_format : BB3_SAMPLE_FORMAT_INT24;
    uint32_t sample_size = format == BB3_SAMPLE_FORMAT_INT16 ? 2 : 3;
    uint32_t header_size = BB3_FIELD_HEADER_SIZE + BB3_FIELD_SAMPLES_HEADER_SIZE + BB3_STREAMS_RAW_TRANSFORM_SIZE;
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
            if (!bb3_streams_raw->get_raw(channel, reading + m, &raw)) {
                break;
            }
            sum += raw;
        }
        if (m < k) {
            break;
        }
        reading += k;

        if (format == BB3_SAMPLE_FORMAT_INT16) {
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
        return bb3_streams_put_raw_float_samples(link, i, 1, first, frame, pos, end);
    }

    uint8_t *q = bb3_streams_put_chunk_header(frame + pos, stream, format, n, seq, n * sample_size + BB3_STREAMS_RAW_TRANSFORM_SIZE);
    if (format == BB3_SAMPLE_FORMAT_INT16) {
        scale *= 256.0f;
    }
    memcpy(q, &offset, sizeof(float));
    memcpy(q + sizeof(float), &scale, sizeof(float));

    link->read_seq[i] = seq + n;
    return (uint32_t)(p - frame);
}

// Puts FIELD_SYNC and FIELD_SAMPLES fields with the samples not sent over the
// link yet, as many as fit in the frame, from pos. Returns the new pos.
static uint32_t bb3_streams_put_samples(bb3_streams_link_t *link, uint8_t *frame, uint32_t pos, uint32_t frame_size) {
    bb3_streams_handle_pulse();

    if (link->sync_pending) {
        uint32_t length = BB3_FIELD_SYNC_HEADER_SIZE + link->sync_count * BB3_FIELD_SYNC_ENTRY_SIZE;
        if (pos + BB3_FIELD_HEADER_SIZE + length <= frame_size) {
            uint8_t *p = frame + pos;
            uint16_t tag = BB3_FIELD_TAG_FIELD_SYNC;
            memcpy(p, &tag, sizeof(tag));
            memcpy(p + sizeof(tag), &length, sizeof(length));
            p += BB3_FIELD_HEADER_SIZE;

            memcpy(p, &link->sync_seq, sizeof(uint32_t));
            p[4] = link->sync_count;
            p[5] = 0;
            p[6] = 0;
            p[7] = 0;
            p += BB3_FIELD_SYNC_HEADER_SIZE;

            for (uint8_t j = 0; j < link->sync_count; j++) {
                const bb3_streams_sync_entry_t *entry = &link->sync[j];
                memcpy(p, &entry->field_index, sizeof(uint16_t));
                p[2] = entry->generation;
                p[3] = entry->flags;
                memcpy(p + 4, &entry->seq, sizeof(uint32_t));
                memcpy(p + 8, &entry->fraction, sizeof(float));
                p += BB3_FIELD_SYNC_ENTRY_SIZE;
            }

            pos += BB3_FIELD_HEADER_SIZE + length;
            link->sync_pending = false;
        }
    }

    uint32_t available[BB3_MAX_STREAMS];
    int num_with_samples = 0;
    for (uint8_t i = 0; i < bb3_num_streams; i++) {
        available[i] = bb3_streams_get_available(link, i);
        if (available[i] > 0) {
            num_with_samples++;
        }
    }

    // each stream gets an equal part of the rest of the frame, the window and
    // bits streams (few samples) first, so the raw ones get what they leave,
    // a raw stream can need more than one chunk
    for (int n = 0; n < 2 * bb3_num_streams && num_with_samples > 0; n++) {
        uint8_t i = (uint8_t)(n % bb3_num_streams);
        if (available[i] == 0 || bb3_streams[i].raw != (n >= bb3_num_streams)) {
            continue;
        }

        uint32_t end = pos + (frame_size - pos) / num_with_samples;
        num_with_samples--;

        if (!bb3_streams[i].raw) {
            pos = bb3_streams_put_ring_samples(link, i, available[i], frame, pos, end);
        } else {
            while (available[i] > 0) {
                uint32_t read_seq = link->read_seq[i];
                uint32_t new_pos = bb3_streams_put_raw_samples(link, i, available[i], frame, pos, end);
                if (new_pos == pos) {
                    if (link->read_seq[i] == read_seq) {
                        // no space
                        break;
                    }
                    // lost samples skipped
                    available[i] = bb3_streams_get_available(link, i);
                    continue;
                }
                pos = new_pos;
                available[i] -= link->read_seq[i] - read_seq;
            }
        }
    }

    return pos;
}

#endif // BB3_MAX_STREAMS > 0

////////////////////////////////////////////////////////////////////////////////
// Status of the channels

#if BB3_STATUS_NUM_CHANNELS > 0

typedef struct {
    uint16_t ques_condition;
    uint16_t ques_event;
    uint16_t oper_condition;
    uint16_t oper_event;
} bb3_channel_status_t;

static bb3_channel_status_t bb3_channel_status[BB3_STATUS_NUM_CHANNELS];

// a condition changed since BB3+ last read the registers
static bool bb3_status_ques_changed;
static bool bb3_status_oper_changed;

typedef struct {
    uint8_t type;
    uint8_t channel;
    char text[BB3_STATUS_EVENT_TEXT_MAX_LENGTH + 1];
} bb3_status_event_t;

static bb3_status_event_t bb3_status_events[BB3_STATUS_EVENT_QUEUE_SIZE];
static uint8_t bb3_status_events_head;
static uint8_t bb3_status_events_count;

static uint16_t bb3_status_update(uint16_t condition, uint16_t bits, bool on, uint16_t *event, bool *changed) {
    uint16_t new_condition = on ? (uint16_t)(condition | bits) : (uint16_t)(condition & ~bits);
    if (new_condition != condition) {
        // positive transitions are latched
        *event |= (uint16_t)(new_condition & ~condition);
        *changed = true;
    }
    return new_condition;
}

void bb3_status_set_ques(uint8_t channel, uint16_t bits, bool on) {
    if (channel < BB3_STATUS_NUM_CHANNELS) {
        bb3_channel_status_t *status = &bb3_channel_status[channel];
        status->ques_condition = bb3_status_update(status->ques_condition, bits, on, &status->ques_event, &bb3_status_ques_changed);
    }
}

void bb3_status_set_oper(uint8_t channel, uint16_t bits, bool on) {
    if (channel < BB3_STATUS_NUM_CHANNELS) {
        bb3_channel_status_t *status = &bb3_channel_status[channel];
        status->oper_condition = bb3_status_update(status->oper_condition, bits, on, &status->oper_event, &bb3_status_oper_changed);
    }
}

uint16_t bb3_status_get_ques(uint8_t channel) {
    return channel < BB3_STATUS_NUM_CHANNELS ? bb3_channel_status[channel].ques_condition : 0;
}

uint16_t bb3_status_get_oper(uint8_t channel) {
    return channel < BB3_STATUS_NUM_CHANNELS ? bb3_channel_status[channel].oper_condition : 0;
}

void bb3_status_push_event(uint8_t type, uint8_t channel, const char *text) {
    if (bb3_status_events_count == BB3_STATUS_EVENT_QUEUE_SIZE) {
        return;
    }
    uint8_t i = (uint8_t)((bb3_status_events_head + bb3_status_events_count) % BB3_STATUS_EVENT_QUEUE_SIZE);
    bb3_status_event_t *event = &bb3_status_events[i];
    event->type = type;
    event->channel = channel;
    strncpy(event->text, text, BB3_STATUS_EVENT_TEXT_MAX_LENGTH);
    event->text[BB3_STATUS_EVENT_TEXT_MAX_LENGTH] = 0;
    bb3_status_events_count++;
}

uint8_t bb3_status_get_stb(void) {
    return
        (bb3_status_events_count > 0 ? BB3_STB_EAV : 0) |
        (bb3_status_ques_changed ? BB3_STB_QUES : 0) |
        (bb3_status_oper_changed ? BB3_STB_OPER : 0);
}

void bb3_status_read_channel(uint8_t channel, uint16_t *ques_condition, uint16_t *ques_event, uint16_t *oper_condition, uint16_t *oper_event) {
    if (channel >= BB3_STATUS_NUM_CHANNELS) {
        *ques_condition = *ques_event = *oper_condition = *oper_event = 0;
        return;
    }

    bb3_channel_status_t *status = &bb3_channel_status[channel];
    *ques_condition = status->ques_condition;
    *ques_event = status->ques_event;
    *oper_condition = status->oper_condition;
    *oper_event = status->oper_event;
    status->ques_event = 0;
    status->oper_event = 0;

    // BB3+ reads all the channels at once
    if (channel == BB3_STATUS_NUM_CHANNELS - 1) {
        bb3_status_ques_changed = false;
        bb3_status_oper_changed = false;
    }
}

bool bb3_status_pop_event(uint8_t *type, uint8_t *channel, char *text, uint32_t text_size) {
    if (bb3_status_events_count == 0) {
        return false;
    }
    bb3_status_event_t *event = &bb3_status_events[bb3_status_events_head];
    *type = event->type;
    *channel = event->channel;
    if (text_size > 0) {
        strncpy(text, event->text, text_size - 1);
        text[text_size - 1] = 0;
    }
    bb3_status_events_head = (uint8_t)((bb3_status_events_head + 1) % BB3_STATUS_EVENT_QUEUE_SIZE);
    bb3_status_events_count--;
    return true;
}

void bb3_status_reset(void) {
    bb3_status_events_head = 0;
    bb3_status_events_count = 0;
}

#endif // BB3_STATUS_NUM_CHANNELS > 0

////////////////////////////////////////////////////////////////////////////////
// SCPI commands

#ifndef BB3_LINK_WITHOUT_SCPI

// MODULE_SCPI_MAX_MESSAGE_SIZE, in module_scpi.h: the longest request and
// response

#define BB3_SCPI_MAX_ERRORS 8

// space before the items in the response buffer for num_errors, errors and
// num_items
#define BB3_SCPI_RESPONSE_HEAD_MAX (1 + 2 * BB3_SCPI_MAX_ERRORS + 2)

enum {
    BB3_SCPI_STATE_IDLE,
    BB3_SCPI_STATE_RECEIVING,
    BB3_SCPI_STATE_READY,
    BB3_SCPI_STATE_RESPONDING
};

struct bb3_scpi_req {
    uint8_t num_errors;
    int16_t errors[BB3_SCPI_MAX_ERRORS];
    uint16_t num_items;
    uint32_t items_length;
    bool overflow;
};

static volatile uint8_t bb3_scpi_state;
static uint16_t bb3_scpi_request_id;
static uint32_t bb3_scpi_request_length;
static uint32_t bb3_scpi_request_received;
static uint8_t bb3_scpi_request[MODULE_SCPI_MAX_MESSAGE_SIZE];

static uint8_t bb3_scpi_response[BB3_SCPI_RESPONSE_HEAD_MAX + MODULE_SCPI_MAX_MESSAGE_SIZE];
static uint32_t bb3_scpi_response_start;
static uint32_t bb3_scpi_response_length;
static uint32_t bb3_scpi_response_sent;

static bb3_scpi_req_t bb3_scpi_req;

static bool bb3_scpi_read(bb3_scpi_reader_t *reader, void *dst, uint32_t length) {
    if ((uint32_t)(reader->end - reader->p) < length) {
        return false;
    }
    memcpy(dst, reader->p, length);
    reader->p += length;
    return true;
}

static bool bb3_scpi_skip(bb3_scpi_reader_t *reader, uint32_t length) {
    if ((uint32_t)(reader->end - reader->p) < length) {
        return false;
    }
    reader->p += length;
    return true;
}

static bool bb3_scpi_read_u8(bb3_scpi_reader_t *reader, uint8_t *value) {
    return bb3_scpi_read(reader, value, sizeof(uint8_t));
}

bool bb3_scpi_read_param(bb3_scpi_reader_t *reader, bb3_scpi_value_t *value, bool allow_list) {
    if (!bb3_scpi_read_u8(reader, &value->type)) {
        return false;
    }

    switch (value->type) {
    case BB3_SCPI_WIRE_TYPE_NONE:
        return true;

    case BB3_SCPI_WIRE_TYPE_INT32:
        return bb3_scpi_read(reader, &value->value.int32, sizeof(int32_t));

    case BB3_SCPI_WIRE_TYPE_CHOICE:
        return bb3_scpi_read(reader, &value->value.choice, sizeof(int32_t));

    case BB3_SCPI_WIRE_TYPE_NUMBER:
        return bb3_scpi_read_u8(reader, &value->value.number.special) &&
            bb3_scpi_read(reader, &value->value.number.value, sizeof(double));

    case BB3_SCPI_WIRE_TYPE_BOOL: {
        uint8_t b;
        if (!bb3_scpi_read_u8(reader, &b)) {
            return false;
        }
        value->value.boolean = b != 0;
        return true;
    }

    case BB3_SCPI_WIRE_TYPE_STRING:
    case BB3_SCPI_WIRE_TYPE_RAW:
        if (!bb3_scpi_read(reader, &value->value.string.length, sizeof(uint16_t))) {
            return false;
        }
        value->value.string.data = (const char *)reader->p;
        return bb3_scpi_skip(reader, value->value.string.length);

    case BB3_SCPI_WIRE_TYPE_BLOCK:
        if (!bb3_scpi_read(reader, &value->value.block.length, sizeof(uint32_t))) {
            return false;
        }
        value->value.block.data = reader->p;
        return bb3_scpi_skip(reader, value->value.block.length);

    case BB3_SCPI_WIRE_TYPE_CHANNEL_LIST:
        if (!bb3_scpi_read_u8(reader, &value->value.channel_list.count)) {
            return false;
        }
        value->value.channel_list.channels = reader->p;
        return bb3_scpi_skip(reader, value->value.channel_list.count);

    case BB3_SCPI_WIRE_TYPE_LIST: {
        if (!allow_list) {
            return false;
        }
        if (!bb3_scpi_read(reader, &value->value.list.count, sizeof(uint16_t))) {
            return false;
        }
        const uint8_t *data = reader->p;
        for (uint16_t i = 0; i < value->value.list.count; i++) {
            bb3_scpi_value_t element;
            if (!bb3_scpi_read_param(reader, &element, false)) {
                return false;
            }
        }
        value->value.list.data = data;
        value->value.list.length = (uint32_t)(reader->p - data);
        return true;
    }
    }

    return false;
}

bool bb3_scpi_list_get(const bb3_scpi_list_t *list, uint16_t index, bb3_scpi_value_t *value) {
    if (index >= list->count) {
        return false;
    }
    bb3_scpi_reader_t reader = { list->data, list->data + list->length };
    for (uint16_t i = 0; i <= index; i++) {
        if (!bb3_scpi_read_param(&reader, value, false)) {
            return false;
        }
    }
    return true;
}

void bb3_scpi_error_push(bb3_scpi_req_t *req, int16_t error) {
    if (req->num_errors < BB3_SCPI_MAX_ERRORS) {
        req->errors[req->num_errors++] = error;
    }
}

static bool bb3_scpi_result(bb3_scpi_req_t *req, uint8_t type, const void *value1, uint32_t length1, const void *value2, uint32_t length2) {
    uint32_t length = 1 + length1 + length2;
    if (req->overflow || req->items_length + length > MODULE_SCPI_MAX_MESSAGE_SIZE - BB3_SCPI_RESPONSE_HEAD_MAX) {
        req->overflow = true;
        return false;
    }
    uint8_t *p = bb3_scpi_response + BB3_SCPI_RESPONSE_HEAD_MAX + req->items_length;
    *p++ = type;
    if (length1) {
        memcpy(p, value1, length1);
        p += length1;
    }
    if (length2) {
        memcpy(p, value2, length2);
    }
    req->items_length += length;
    req->num_items++;
    return true;
}

bool bb3_scpi_result_int32(bb3_scpi_req_t *req, int32_t value) {
    return bb3_scpi_result(req, BB3_SCPI_WIRE_TYPE_INT32, &value, sizeof(value), 0, 0);
}

bool bb3_scpi_result_number(bb3_scpi_req_t *req, double value) {
    uint8_t special = BB3_SCPI_NUMBER_VALUE;
    return bb3_scpi_result(req, BB3_SCPI_WIRE_TYPE_NUMBER, &special, sizeof(special), &value, sizeof(value));
}

bool bb3_scpi_result_bool(bb3_scpi_req_t *req, bool value) {
    uint8_t b = value ? 1 : 0;
    return bb3_scpi_result(req, BB3_SCPI_WIRE_TYPE_BOOL, &b, sizeof(b), 0, 0);
}

bool bb3_scpi_result_choice(bb3_scpi_req_t *req, int32_t value) {
    return bb3_scpi_result(req, BB3_SCPI_WIRE_TYPE_CHOICE, &value, sizeof(value), 0, 0);
}

bool bb3_scpi_result_text(bb3_scpi_req_t *req, const char *text, uint16_t length) {
    return bb3_scpi_result(req, BB3_SCPI_WIRE_TYPE_STRING, &length, sizeof(length), text, length);
}

bool bb3_scpi_result_raw(bb3_scpi_req_t *req, const char *text, uint16_t length) {
    return bb3_scpi_result(req, BB3_SCPI_WIRE_TYPE_RAW, &length, sizeof(length), text, length);
}

bool bb3_scpi_result_block(bb3_scpi_req_t *req, const void *data, uint32_t length) {
    return bb3_scpi_result(req, BB3_SCPI_WIRE_TYPE_BLOCK, &length, sizeof(length), data, length);
}

// A BB3_FIELD_TAG_SCPI_REQUEST chunk received from BB3+, false if the field is
// something else. The request is executed by bb3_scpi_poll once complete.
static bool bb3_scpi_on_field(uint16_t tag, const uint8_t *value, uint32_t length) {
    if (tag != BB3_FIELD_TAG_SCPI_REQUEST) {
        return false;
    }

    if (length < BB3_SCPI_CHUNK_HEADER_SIZE) {
        return true;
    }

    uint16_t request_id;
    uint8_t chunk_flags;
    uint32_t total_length;
    uint32_t offset;
    memcpy(&request_id, value, sizeof(request_id));
    chunk_flags = value[2];
    memcpy(&total_length, value + 4, sizeof(total_length));
    memcpy(&offset, value + 8, sizeof(offset));

    const uint8_t *data = value + BB3_SCPI_CHUNK_HEADER_SIZE;
    uint32_t data_length = length - BB3_SCPI_CHUNK_HEADER_SIZE;

    if (chunk_flags & BB3_SCPI_CHUNK_FIRST) {
        if (bb3_scpi_state == BB3_SCPI_STATE_READY || bb3_scpi_state == BB3_SCPI_STATE_RESPONDING) {
            // BB3+ sends a new request only after the response, this one
            // is dropped and BB3+ will report a timeout
            return true;
        }
        if (total_length > MODULE_SCPI_MAX_MESSAGE_SIZE) {
            bb3_scpi_state = BB3_SCPI_STATE_IDLE;
            return true;
        }
        bb3_scpi_request_id = request_id;
        bb3_scpi_request_length = total_length;
        bb3_scpi_request_received = 0;
        bb3_scpi_state = BB3_SCPI_STATE_RECEIVING;
    } else if (bb3_scpi_state != BB3_SCPI_STATE_RECEIVING || request_id != bb3_scpi_request_id) {
        return true;
    }

    if (offset != bb3_scpi_request_received || offset + data_length > bb3_scpi_request_length) {
        bb3_scpi_state = BB3_SCPI_STATE_IDLE;
        return true;
    }

    memcpy(bb3_scpi_request + offset, data, data_length);
    bb3_scpi_request_received += data_length;

    if (chunk_flags & BB3_SCPI_CHUNK_LAST) {
        bb3_scpi_state = bb3_scpi_request_received == bb3_scpi_request_length
            ? BB3_SCPI_STATE_READY
            : BB3_SCPI_STATE_IDLE;
    }

    return true;
}

static int bb3_scpi_execute(bb3_scpi_req_t *req) {
    bb3_scpi_command_t command;
    bb3_scpi_reader_t *reader = &command.params;
    reader->p = bb3_scpi_request;
    reader->end = bb3_scpi_request + bb3_scpi_request_length;

    if (!bb3_scpi_read(reader, &command.id, sizeof(uint16_t)) ||
        !bb3_scpi_read_u8(reader, &command.channel) ||
        !bb3_scpi_read_u8(reader, &command.num_suffixes)) {
        return BB3_SCPI_DECODE_ERROR;
    }

    if (command.num_suffixes > BB3_SCPI_MAX_SUFFIXES) {
        return BB3_SCPI_DECODE_ERROR;
    }
    for (uint8_t i = 0; i < command.num_suffixes; i++) {
        if (!bb3_scpi_read(reader, &command.suffixes[i], sizeof(int32_t))) {
            return BB3_SCPI_DECODE_ERROR;
        }
    }

    if (!bb3_scpi_read_u8(reader, &command.num_params)) {
        return BB3_SCPI_DECODE_ERROR;
    }

    return module_scpi_dispatch(req, &command);
}

void bb3_scpi_poll(void) {
    if (bb3_scpi_state != BB3_SCPI_STATE_READY) {
        return;
    }

    bb3_scpi_req_t *req = &bb3_scpi_req;
    memset(req, 0, sizeof(*req));

    int result = bb3_scpi_execute(req);

    if (req->overflow) {
        req->num_items = 0;
        req->items_length = 0;
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_TOO_MUCH_DATA);
    } else if (result == BB3_SCPI_UNKNOWN_COMMAND) {
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_UNDEFINED_HEADER);
    } else if (result == BB3_SCPI_DECODE_ERROR) {
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_DATA_TYPE_ERROR);
    } else if (result != BB3_SCPI_OK && req->num_errors == 0) {
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_EXECUTION_ERROR);
    }

    // num_errors, errors and num_items are put just before the items
    uint32_t head_length = 1 + 2 * req->num_errors + 2;
    uint8_t *p = bb3_scpi_response + BB3_SCPI_RESPONSE_HEAD_MAX - head_length;
    bb3_scpi_response_start = (uint32_t)(p - bb3_scpi_response);
    *p++ = req->num_errors;
    memcpy(p, req->errors, 2 * req->num_errors);
    p += 2 * req->num_errors;
    memcpy(p, &req->num_items, sizeof(uint16_t));

    bb3_scpi_response_length = head_length + req->items_length;
    bb3_scpi_response_sent = 0;
    bb3_scpi_state = BB3_SCPI_STATE_RESPONDING;
}

// Puts the next BB3_FIELD_TAG_SCPI_RESPONSE field (field header included) in
// dst if there is a response to send, returns the number of bytes written.
static uint32_t bb3_scpi_put_response(uint8_t *dst, uint32_t max_length) {
    if (bb3_scpi_state != BB3_SCPI_STATE_RESPONDING) {
        return 0;
    }

    uint32_t header_length = BB3_FIELD_HEADER_SIZE + BB3_SCPI_CHUNK_HEADER_SIZE;
    if (max_length <= header_length) {
        return 0;
    }

    uint32_t offset = bb3_scpi_response_sent;
    uint32_t chunk_length = bb3_scpi_response_length - offset;
    if (chunk_length > max_length - header_length) {
        chunk_length = max_length - header_length;
    }

    uint8_t chunk_flags = 0;
    if (offset == 0) {
        chunk_flags |= BB3_SCPI_CHUNK_FIRST;
    }
    if (offset + chunk_length == bb3_scpi_response_length) {
        chunk_flags |= BB3_SCPI_CHUNK_LAST;
    }

    uint16_t tag = BB3_FIELD_TAG_SCPI_RESPONSE;
    uint32_t field_length = BB3_SCPI_CHUNK_HEADER_SIZE + chunk_length;

    uint8_t *p = dst;
    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &field_length, sizeof(field_length));
    p += sizeof(field_length);

    memcpy(p, &bb3_scpi_request_id, sizeof(uint16_t));
    p[2] = chunk_flags;
    p[3] = 0;
    memcpy(p + 4, &bb3_scpi_response_length, sizeof(uint32_t));
    memcpy(p + 8, &offset, sizeof(uint32_t));
    p += BB3_SCPI_CHUNK_HEADER_SIZE;

    memcpy(p, bb3_scpi_response + bb3_scpi_response_start + offset, chunk_length);

    bb3_scpi_response_sent += chunk_length;
    if (chunk_flags & BB3_SCPI_CHUNK_LAST) {
        bb3_scpi_state = BB3_SCPI_STATE_IDLE;
    }

    return header_length + chunk_length;
}

#endif // BB3_LINK_WITHOUT_SCPI

////////////////////////////////////////////////////////////////////////////////
// Frames

void bb3_link_init(const bb3_link_callbacks_t *callbacks, const uint8_t *assets, uint32_t assets_size) {
    bb3_callbacks = callbacks;
    bb3_assets = assets;
    bb3_assets_size = assets_size;
#ifndef BB3_LINK_WITHOUT_SCPI
    bb3_scpi_state = BB3_SCPI_STATE_IDLE;
#endif
}

void bb3_on_frame_received(bb3_link_t *link, const uint8_t *frame, uint32_t frame_size) {
    const bb3_link_callbacks_t *cb = bb3_callbacks;
    bool streams_changed = false;

    uint32_t pos = 0;
    while (pos + BB3_FIELD_HEADER_SIZE <= frame_size) {
        uint16_t tag;
        uint32_t length;
        memcpy(&tag, frame + pos, sizeof(tag));
        memcpy(&length, frame + pos + sizeof(tag), sizeof(length));

        if (tag == BB3_FIELD_TAG_NONE) {
            break;
        }

        pos += BB3_FIELD_HEADER_SIZE;

        if (length > frame_size - pos) {
            break;
        }

        const uint8_t *value = frame + pos;

        if (tag >= BB3_MODULE_FIELD_TAG_START && tag < BB3_MODULE_FIELD_TAG_START + MODULE_NUM_FIELDS) {
            bb3_on_module_field(tag, value, length);
#ifndef BB3_LINK_WITHOUT_SCPI
        } else if (bb3_scpi_on_field(tag, value, length)) {
            // SCPI request chunk, executed in bb3_scpi_poll()
#endif
        } else if (tag == BB3_FIELD_TAG_ASSETS) {
            // BB3+ (re)started: the assets go over this link from the next frame
            // on, from the beginning even if already sending, and then all the
            // fields again
            link->assets_sending = true;
            link->assets_pos = 0;
            memset(link->field_versions, 0, sizeof(link->field_versions));
        } else if (tag == BB3_FIELD_TAG_SYNC) {
            // the fields received before SYNC are processed, so SYNC_ACK goes
            // in the next frame, BB3+ sends the sync pulse after it
            if (length == sizeof(uint32_t)) {
                memcpy(&link->sync_seq, value, sizeof(uint32_t));
                link->sync_ack_pending = true;
#if BB3_MAX_STREAMS > 0
                // the field sample streams take their positions at the pulse
                bb3_streams_on_sync_field(&link->streams, link->sync_seq);
#endif
                if (cb->on_sync_field) {
                    cb->on_sync_field(link->sync_seq);
                }
            }
#if BB3_MAX_STREAMS > 0
        } else if (tag == BB3_FIELD_TAG_FIELD_STREAM) {
            bb3_streams_on_stream_field(value, length);
            streams_changed = true;
#endif
        } else if (tag == BB3_FIELD_TAG_INHIBIT) {
            if (length == sizeof(uint8_t) && cb->on_inhibit) {
                cb->on_inhibit(value[0] != 0);
            }
        } else if (tag == BB3_FIELD_TAG_ALL_OUTPUTS_OFF) {
            if (cb->on_all_outputs_off) {
                cb->on_all_outputs_off();
            }
        }

        pos += length;
    }

    if (streams_changed && cb->on_streams_changed) {
        cb->on_streams_changed();
    }
}

void bb3_request_sync(void) {
    bb3_sync_requested = true;
}

void bb3_set_adc_sps_rate(uint32_t rate) {
    bb3_adc_sps_rate = rate;
    bb3_adc_sps_rate_set = true;
}

// Puts the next part of the assets field (tag, length, data) in the frame.
// The field starts at the beginning of the first frame and can span multiple
// frames, the frames carrying the assets contain nothing else.
static void bb3_put_assets(bb3_writer_t *writer, bb3_link_t *link) {
    uint8_t *frame = writer->buffer;
    uint32_t pos = 0;

    if (link->assets_pos == 0) {
        uint16_t tag = BB3_FIELD_TAG_ASSETS;
        uint32_t length = bb3_assets_size;
        memcpy(frame, &tag, sizeof(tag));
        memcpy(frame + sizeof(tag), &length, sizeof(length));
        pos = BB3_FIELD_HEADER_SIZE;
    }

    uint32_t n = bb3_assets_size - link->assets_pos;
    if (n > writer->size - pos) {
        n = writer->size - pos;
    }
    memcpy(frame + pos, bb3_assets + link->assets_pos, n);
    link->assets_pos += n;

    if (link->assets_pos == bb3_assets_size) {
        link->assets_sending = false;
    }

    writer->pos = pos + n;
}

uint32_t bb3_build_frame(bb3_link_t *link, uint8_t *frame, uint32_t frame_size) {
    bb3_writer_t writer = { frame, frame_size, 0 };

    // the first field, so it always fits, after the frames with the assets
    // (they contain nothing else)
    if (link->sync_ack_pending && !link->assets_sending) {
        bb3_put_field(&writer, BB3_FIELD_TAG_SYNC_ACK, &link->sync_seq, sizeof(link->sync_seq));
        link->sync_ack_pending = false;
    }

    if (link->assets_sending) {
        bb3_put_assets(&writer, link);
        return writer.pos;
    }

#ifndef BB3_LINK_WITHOUT_SCPI
    // SCPI response before the state fields, which are sent in every frame
    // anyway
    writer.pos += bb3_scpi_put_response(writer.buffer + writer.pos, writer.size - writer.pos);
#endif

    // stays requested until it fits in a frame
    if (bb3_sync_requested && bb3_put_field(&writer, BB3_FIELD_TAG_SYNC_REQUEST, NULL, 0)) {
        bb3_sync_requested = false;
    }

    if (bb3_adc_sps_rate_set) {
        bb3_put_field(&writer, BB3_FIELD_TAG_DIAG_ADC_SPS_RATE, &bb3_adc_sps_rate, sizeof(bb3_adc_sps_rate));
    }

    // transfer rate of the link this frame is sent over
    bb3_put_field(&writer, BB3_FIELD_TAG_DIAG_SPI_TRANSFER_RATE, &link->transfer_rate, sizeof(link->transfer_rate));

    bb3_put_module_fields(&writer, link);

#if BB3_MAX_STREAMS > 0
    // the samples fill the rest of the frame, the others are sent in the
    // next frames
    writer.pos = bb3_streams_put_samples(&link->streams, writer.buffer, writer.pos, writer.size);
#endif

    return writer.pos;
}

#endif // BB3_WAVEFORM_ONLY
