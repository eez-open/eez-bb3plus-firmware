#ifndef FIELD_STREAM_H
#define FIELD_STREAM_H

////////////////////////////////////////////////////////////////////////////////
// Sample streams of the sampled module fields: AIN1 .. AIN4 (ain1 .. ain4) and
// the DIN pins (din, a bit field), the shared module implementation in
// eez-bb3plus-module-interface/bb3-module.c, see bb3-module.h.
//
// Each reading (readings.c) is one sample: the analog inputs i24 (i16 at 32
// and 64 kSPS, they have 16 bits), the DIN pins their state at the reading
// (read once per window, 1 ms of readings). The ADC rate follows the fastest
// analog input stream (streams_update_rate).

#include <stdint.h>

#define BB3_MAX_STREAMS 5
#include <bb3-module.h>

// All streams stopped (until BB3+ asks for them).
void streams_init(void);

// The measured reading rate (readings.c).
void streams_set_readings_per_second(double readings_per_second);

// After the FIELD_STREAM fields of a frame: switches the ADC rate to the one
// the analog input streams need (16, 32 or 64 kSPS).
void streams_update_rate(void);

// readings.c: the readings before seq were at the old rate, the readings from
// seq on are at the rate.
void streams_on_rate_change(uint32_t rate, uint32_t seq);

#endif // FIELD_STREAM_H
