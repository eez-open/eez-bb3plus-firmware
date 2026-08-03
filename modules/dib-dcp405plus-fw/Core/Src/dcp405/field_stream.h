#ifndef FIELD_STREAM_H
#define FIELD_STREAM_H

////////////////////////////////////////////////////////////////////////////////
// Sample streams of the sampled custom fields: U, I and P of the power channel
// (ch_u_mon, ch_i_mon, ch_p_mon), the shared module implementation in
// bb3-plus-dib-interface/bb3p-field-stream.c, see bb3p-field-stream.h.
//
// The readings are the ADC samples (hw_mon_write_seq), the window is the
// measurement window of the channel (FS_MIN_PERIOD_MS). U and I can be faster
// than the window, from the raw ADC readings: i16 of one reading (16.1
// effective bits at 128 kSPS), i24 of the average of more.

#define BB3P_FS_MAX_STREAMS 3
#include "../../../../eez-bb3plus-cm5-firmware/bb3-plus-dib-interface/bb3p-field-stream.h"

#define FS_MIN_PERIOD_MS 1

// All streams stopped (until BB3+ asks for them).
void fs_init(uint32_t readings_per_second);

// Measurement window: calibrated U and I, the average of the num_readings ADC
// readings before the reading end_seq.
void fs_on_measurement(float u, float i, uint32_t num_readings, uint32_t end_seq);

#endif // FIELD_STREAM_H
