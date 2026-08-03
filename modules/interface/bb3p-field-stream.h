#ifndef BB3P_FIELD_STREAM_H
#define BB3P_FIELD_STREAM_H

/*
    Module side of the field sample streams (FIELD_STREAM, FIELD_SAMPLES and
    FIELD_SYNC in bb3p-dib-module.h), shared by the DIB module firmwares.

    The module defines BB3P_FS_MAX_STREAMS (the number of its sampled fields)
    before it includes this file, and compiles bb3p-field-stream.c the same
    way, from one of its source files:

        #define BB3P_FS_MAX_STREAMS 3
        #include ".../bb3p-field-stream.c"

    The time base are the readings of the module (e.g. the ADC conversions),
    numbered from 0 by the module (wraps around). A sample is a whole number
    of readings from the reading the stream started at, so the sample period
    follows the reading clock and never drifts. The module measures in
    windows of window_readings readings (e.g. 1 ms) and pushes the value of
    each window. Kinds of the streams:

    BB3P_FS_WINDOWS  float samples from the windows (bb3p_fs_push_window),
                     the average weighted by the window length in readings,
                     the period is at least one window.
    BB3P_FS_RAW      as BB3P_FS_WINDOWS, shorter periods from the raw
                     readings (bb3p_fs_raw_t): the reading, or the average of
                     more, with the transform to the value of the chunk
                     (float samples if the transform is not linear, or the
                     sample spans its change or has an invalid reading).
    BB3P_FS_BITS     bit pattern of a bit field from the windows
                     (bb3p_fs_push_bits), BB3P_SAMPLE_FORMAT_UINT8, the state
                     at the end of the period, the period is at least one
                     window.

    The streams can start at the DIB SYNC pulse that follows the next DIB_SYNC
    field (BB3P_FIELD_STREAM_FLAG_START_ON_DIB_SYNC) and the stream positions
    at each such pulse go to BB3+ (FIELD_SYNC).
*/

#include <stdbool.h>
#include <stdint.h>

#ifndef BB3P_FS_MAX_STREAMS
#error "define BB3P_FS_MAX_STREAMS before including bb3p-field-stream.h"
#endif

// Window and bits samples of each stream not sent yet. If a link falls
// further behind, the oldest samples are lost (sequence number jump), the
// same for the raw samples older than the readings kept by the module.
#ifndef BB3P_FS_RING_SIZE
#define BB3P_FS_RING_SIZE 64
#endif

#define BB3P_FS_WINDOWS 0
#define BB3P_FS_RAW 1
#define BB3P_FS_BITS 2

typedef struct {
    // custom field index (tag - BB3P_CUSTOM_FIELD_TAG_START)
    uint16_t field_index;
    // BB3P_FS_...
    uint8_t kind;
    // BB3P_FS_RAW: the channel of the raw readings (bb3p_fs_raw_t)
    uint8_t channel;
} bb3p_fs_stream_def_t;

// Raw readings of the module, for the BB3P_FS_RAW streams.
typedef struct {
    // the number of the readings taken so far and the oldest reading still
    // kept
    uint32_t (*write_seq)(void);
    uint32_t (*oldest_seq)(void);
    // raw value of the reading of the channel, false if it is invalid (e.g.
    // lost or while the range settles)
    bool (*get_raw)(uint8_t channel, uint32_t seq, int32_t *raw);
    // value = offset + scale * raw for the reading seq, the same up to
    // *end_seq (if *has_end), false if not linear (raw_to_value is used)
    bool (*get_transform)(uint8_t channel, uint32_t seq, float *offset, float *scale, uint32_t *end_seq, bool *has_end);
    float (*raw_to_value)(uint8_t channel, uint32_t seq, int32_t raw);
    // format of the samples of one reading: BB3P_SAMPLE_FORMAT_INT16 (the top
    // 16 bits of the signed 24-bit reading) or BB3P_SAMPLE_FORMAT_INT24, the
    // averages of more readings are BB3P_SAMPLE_FORMAT_INT24
    uint8_t one_reading_format;
} bb3p_fs_raw_t;

// Position of a stream at a DIB SYNC pulse (BB3P_FIELD_TAG_FIELD_SYNC)
typedef struct {
    uint16_t field_index;
    uint8_t generation;
    uint8_t flags; // BB3P_FIELD_SYNC_FLAG_...
    uint32_t seq;
    float fraction;
} bb3p_fs_sync_entry_t;

// Streams sent over a comm link with the master, one for each link.
typedef struct {
    // sequence number of the next sample to send, of this generation
    uint32_t read_seq[BB3P_FS_MAX_STREAMS];
    uint8_t generation[BB3P_FS_MAX_STREAMS];

    // FIELD_SYNC to send: the positions at the DIB SYNC pulse that followed
    // the DIB_SYNC field with sync_seq received over this link
    bool sync_pending;
    uint32_t sync_seq;
    uint8_t sync_count;
    bb3p_fs_sync_entry_t sync[BB3P_FS_MAX_STREAMS];
} bb3p_fs_link_t;

// All the streams stopped (until BB3+ asks for them). raw can be NULL if
// there are no BB3P_FS_RAW streams.
void bb3p_fs_init(const bb3p_fs_stream_def_t *defs, uint8_t num_streams, const bb3p_fs_raw_t *raw, double readings_per_second, uint32_t window_readings);

// The measured rate of the readings, the streams started from now on report
// their period by it.
void bb3p_fs_set_readings_per_second(double readings_per_second);

// BB3P_FIELD_TAG_FIELD_STREAM received from BB3+.
void bb3p_fs_on_stream_field(const uint8_t *value, uint32_t length);

// BB3P_FIELD_TAG_DIB_SYNC received over the link: the next DIB SYNC pulse
// belongs to it.
void bb3p_fs_on_dib_sync_field(bb3p_fs_link_t *link, uint32_t seq);

// DIB SYNC pulse (rising edge), can be called from an interrupt: seq is the
// number of the readings taken before the pulse, fraction (0 .. 1) the part of
// the reading in progress (seq) before the pulse, 0 if not known. A stream
// that starts at the pulse starts with the reading seq.
void bb3p_fs_on_dib_sync_pulse(uint32_t seq, float fraction);

// The value of the stream (index in defs) in the window of the num_readings
// readings before the reading end_seq. All the windows are pushed, in order.
void bb3p_fs_push_window(uint8_t stream, float value, uint32_t num_readings, uint32_t end_seq);
void bb3p_fs_push_bits(uint8_t stream, uint8_t bits, uint32_t num_readings, uint32_t end_seq);

// Puts BB3P_FIELD_TAG_FIELD_SYNC and BB3P_FIELD_TAG_FIELD_SAMPLES fields with
// the samples not sent over the link yet, as many as fit in the frame, from
// pos. Returns the new pos.
uint32_t bb3p_fs_put_samples(bb3p_fs_link_t *link, uint8_t *frame, uint32_t pos, uint32_t frame_size);

#endif // BB3P_FIELD_STREAM_H
