#ifndef FIELD_STREAM_H
#define FIELD_STREAM_H

#include <stdbool.h>
#include <stdint.h>

////////////////////////////////////////////////////////////////////////////////
// Sample streams of the sampled custom fields, see BB3P_FIELD_TAG_FIELD_STREAM,
// BB3P_FIELD_TAG_FIELD_SAMPLES and BB3P_FIELD_TAG_FIELD_SYNC in
// bb3p-dib-module.h. BB3+ asks for each field at the period it needs (the YT
// graphs, the data logging).
//
// Hardware independent: the time base are the ADC readings, numbered as by
// hw_mon_write_seq(). A sample is a whole number of readings from the reading
// the stream started at, so the sample period follows the ADC clock and never
// drifts. Samples with the period from FS_MIN_PERIOD_MS are made from the
// measurement windows (the average of the ADC readings in each window) by
// their length in readings, float values. The U and I streams can be faster,
// those samples are made from the raw readings (hw_get_mon_reading): i16 of
// one reading, i24 of the average of more, with the transform to the
// calibrated value (ch_get_mon_transform), float if the calibration is not
// linear.

// U, I and P of the power channel (ch_u_mon, ch_i_mon, ch_p_mon)
#define FS_NUM_STREAMS 3

#define FS_MIN_PERIOD_MS 1

// Float samples of each stream not sent yet: 64 ms at 1 kSPS. If a link falls
// further behind the oldest samples are lost (sequence number jump), the same
// for the raw samples older than the readings kept by the hardware.
#define FS_RING_SIZE 64

// Position of a stream at a DIB SYNC pulse (BB3P_FIELD_TAG_FIELD_SYNC)
typedef struct {
    uint16_t field_index;
    uint8_t generation;
    uint8_t flags; // BB3P_FIELD_SYNC_FLAG_...
    uint32_t seq;
    float fraction;
} fs_sync_entry_t;

// Streams sent over a comm link with the master (part of dcp405_link_t)
typedef struct {
    // sequence number of the next sample to send, of this generation
    uint32_t read_seq[FS_NUM_STREAMS];
    uint8_t generation[FS_NUM_STREAMS];

    // FIELD_SYNC to send: the positions at the DIB SYNC pulse that followed
    // the DIB_SYNC field with sync_seq received over this link
    bool sync_pending;
    uint32_t sync_seq;
    uint8_t sync_count;
    fs_sync_entry_t sync[FS_NUM_STREAMS];
} fs_link_t;

// All streams stopped (until BB3+ asks for them).
void fs_init(uint32_t readings_per_second);

// BB3P_FIELD_TAG_FIELD_STREAM received from BB3+.
void fs_on_stream_field(const uint8_t *value, uint32_t length);

// BB3P_FIELD_TAG_DIB_SYNC received over the link: the next DIB SYNC pulse
// belongs to it.
void fs_on_dib_sync_field(fs_link_t *link, uint32_t seq);

// DIB SYNC pulse (rising edge), can be called from an interrupt: seq is
// hw_mon_write_seq() at the pulse.
void fs_on_dib_sync_pulse(uint32_t seq);

// Measurement window: calibrated U and I, the average of the num_readings ADC
// readings before the reading end_seq.
void fs_on_measurement(float u, float i, uint32_t num_readings, uint32_t end_seq);

// Puts BB3P_FIELD_TAG_FIELD_SYNC and BB3P_FIELD_TAG_FIELD_SAMPLES fields with
// the samples not sent over the link yet, as many as fit in the frame, from
// pos. Returns the new pos.
uint32_t fs_put_samples(fs_link_t *link, uint8_t *frame, uint32_t pos, uint32_t frame_size);

#endif // FIELD_STREAM_H
