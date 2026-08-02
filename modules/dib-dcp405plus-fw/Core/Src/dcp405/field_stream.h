#ifndef FIELD_STREAM_H
#define FIELD_STREAM_H

#include <stdbool.h>
#include <stdint.h>

////////////////////////////////////////////////////////////////////////////////
// Sample streams of the sampled custom fields, see BB3P_FIELD_TAG_FIELD_STREAM
// and BB3P_FIELD_TAG_FIELD_SAMPLES in bb3p-dib-module.h. BB3+ asks for each
// field at the period it needs (the YT graphs, later the data logging).
//
// Hardware independent: a sample is made from the measurement windows (the
// average of the ADC readings in each window) by their length in ADC
// readings, so the sample period follows the ADC clock and never drifts. The
// shortest period is FS_MIN_PERIOD_MS, the measurement window.

// U, I and P of the power channel (ch_u_mon, ch_i_mon, ch_p_mon)
#define FS_NUM_STREAMS 3

#define FS_MIN_PERIOD_MS 1

// Samples of each stream not sent yet: 64 ms at 1 kSPS. If a link falls
// further behind the oldest samples are lost (sequence number jump).
#define FS_RING_SIZE 64

// Streams sent over a comm link with the master (part of dcp405_link_t)
typedef struct {
    // sequence number of the next sample to send, of this generation
    uint32_t read_seq[FS_NUM_STREAMS];
    uint8_t generation[FS_NUM_STREAMS];
} fs_link_t;

// All streams stopped (until BB3+ asks for them).
void fs_init(uint32_t readings_per_second);

// BB3P_FIELD_TAG_FIELD_STREAM received from BB3+.
void fs_on_stream_field(const uint8_t *value, uint32_t length);

// Measurement window: calibrated U and I, the average of num_readings ADC
// readings.
void fs_on_measurement(float u, float i, uint32_t num_readings);

// Puts BB3P_FIELD_TAG_FIELD_SAMPLES fields with the samples not sent over
// the link yet, as many as fit in the frame, from pos. Returns the new pos.
uint32_t fs_put_samples(fs_link_t *link, uint8_t *frame, uint32_t pos, uint32_t frame_size);

#endif // FIELD_STREAM_H
