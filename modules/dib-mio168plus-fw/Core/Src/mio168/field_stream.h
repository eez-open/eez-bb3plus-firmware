#ifndef FIELD_STREAM_H
#define FIELD_STREAM_H

////////////////////////////////////////////////////////////////////////////////
// Sample streams of the sampled custom fields: AIN1 .. AIN4 (ain1 .. ain4) and
// the DIN pins (din, a bit field), the shared module implementation in
// eez-bb3plus-module-interface/bb3-field-stream.c, see bb3-field-stream.h.
//
// The readings are the ADC readings (readings.c), the window is one AIN sample
// (1 ms of readings). The analog inputs can be faster than the window, from
// the raw readings: i24 of one reading or of the average of more (i16 of one
// reading at 32 and 64 kSPS, they have 16 bits). The DIN state is read once
// per window. The ADC rate follows the fastest raw stream (fs_update_rate).

#include <stdint.h>

#define BB3_FS_MAX_STREAMS 5
#include "../../../../eez-bb3plus-cm5-firmware/eez-bb3plus-module-interface/bb3-field-stream.h"

// All streams stopped (until BB3+ asks for them).
void fs_init(void);

// The measured reading rate (readings.c).
void fs_set_readings_per_second(double readings_per_second);

// The window of num_readings readings before the reading end_seq: the
// calibrated values of the analog inputs (NAN if not valid) and the DIN state
// at its end.
void fs_on_window(const float *ain, uint8_t din, uint32_t num_readings, uint32_t end_seq);

// After the FIELD_STREAM fields of a frame: switches the ADC rate to the one
// the raw streams need (16, 32 or 64 kSPS).
void fs_update_rate(void);

// readings.c: the windows before the reading seq were at the old rate, the
// readings from seq on are at the rate.
void fs_on_rate_change(uint32_t rate, uint32_t seq);

#endif // FIELD_STREAM_H
