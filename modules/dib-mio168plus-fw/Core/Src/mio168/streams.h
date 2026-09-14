#ifndef STREAMS_H
#define STREAMS_H

////////////////////////////////////////////////////////////////////////////////
// Sample streams of the sampled module fields: AIN1 .. AIN4 (ain1 .. ain4) and
// the DIN pins (din, a bit field), see "Field sample streams" in
// docs/module_protocol.md. The shared module implementation is in
// eez-bb3plus-module-interface/bb3-module.c, see bb3-module.h
// (BB3_MAX_STREAMS is in mio168.h).
//
// Each reading (readings.c) is one sample: the analog inputs i24 (i16 at 32
// and 64 kSPS, they have 16 bits), the DIN pins their state at the reading
// (read once per window, 1 ms of readings). The ADC rate follows the fastest
// analog input stream (streams_update_rate).

#include <stdint.h>

// All streams stopped (until BB3+ asks for them). Called by protocol_init,
// with bb3_link_init.
void streams_init(void);

// The measured reading rate (readings.c).
void streams_set_readings_per_second(double readings_per_second);


#endif // STREAMS_H
