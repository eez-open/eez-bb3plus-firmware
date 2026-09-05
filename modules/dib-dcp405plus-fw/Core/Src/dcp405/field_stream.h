#ifndef FIELD_STREAM_H
#define FIELD_STREAM_H

////////////////////////////////////////////////////////////////////////////////
// Sample streams of the sampled custom fields: U, I and P of the power channel
// (ch_u_mon, ch_i_mon, ch_p_mon), the shared module implementation in
// eez-bb3plus-module-interface/bb3-field-stream.c, see bb3-field-stream.h.
//
// The readings are the ADC samples (hw_mon_write_seq), the window is the
// measurement window of the channel (FS_MIN_PERIOD_MS). U and I can be faster
// than the window, from the raw ADC readings: i24 of one reading (i16 above
// 85.3 kSPS, 15.6 effective bits at 128 kSPS) or of the average of more. The
// ADC rate is CH_MON_SAMPLE_RATE_DEFAULT unless a raw stream needs a faster
// one (fs_update_rate).

#define BB3_FS_MAX_STREAMS 3
#include "../../../../eez-bb3plus-cm5-firmware/eez-bb3plus-module-interface/bb3-field-stream.h"

#define FS_MIN_PERIOD_MS 1

// All streams stopped (until BB3+ asks for them), at the current ADC rate
// (hw_mon_sample_rate).
void fs_init(void);

// After the FIELD_STREAM fields of a frame: switches the ADC to the rate the
// raw streams need.
void fs_update_rate(void);

// Measurement window: calibrated U and I, the average of the num_readings ADC
// readings before the reading end_seq.
void fs_on_measurement(float u, float i, uint32_t num_readings, uint32_t end_seq);

#endif // FIELD_STREAM_H
