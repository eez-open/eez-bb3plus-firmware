#ifndef FIELD_STREAM_H
#define FIELD_STREAM_H

////////////////////////////////////////////////////////////////////////////////
// Sample streams of the sampled custom fields: AIN1 .. AIN4 (ain1 .. ain4) and
// the DIN pins (din, a bit field), the shared module implementation in
// bb3-plus-dib-interface/bb3p-field-stream.c, see bb3p-field-stream.h.
//
// The readings are the ADC readings (readings.c), the window is one AIN sample
// (AIN_WINDOW_READINGS readings, 1 ms). The analog inputs can be faster than
// the window, from the raw readings: i24 of one reading or of the average of
// more. The DIN state is read once per window.

#include <stdint.h>

#define BB3P_FS_MAX_STREAMS 5
#include "../../../../eez-bb3plus-cm5-firmware/bb3-plus-dib-interface/bb3p-field-stream.h"

// All streams stopped (until BB3+ asks for them).
void fs_init(void);

// The measured reading rate (readings.c).
void fs_set_readings_per_second(double readings_per_second);

// The window of AIN_WINDOW_READINGS readings before the reading end_seq: the
// calibrated values of the analog inputs (NAN if not valid) and the DIN state
// at its end.
void fs_on_window(const float *ain, uint8_t din, uint32_t end_seq);

#endif // FIELD_STREAM_H
