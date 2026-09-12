#ifndef FIELD_STREAM_H
#define FIELD_STREAM_H

////////////////////////////////////////////////////////////////////////////////
// Sample streams of the sampled module fields: U and I of the power channel
// (ch_u_mon, ch_i_mon), the shared module implementation in
// eez-bb3plus-module-interface/bb3-module.c, see bb3-module.h.
//
// Each raw ADC reading (hw_mon_write_seq) is one sample, i24 (i16 above
// 85.3 kSPS, 15.6 effective bits at 128 kSPS). The ADC rate is
// CH_MON_SAMPLE_RATE_DEFAULT unless a stream needs a faster one
// (streams_update_rate).

#define BB3_MAX_STREAMS 2
#include <bb3-module.h>

// All streams stopped (until BB3+ asks for them), at the current ADC rate
// (hw_mon_sample_rate).
void streams_init(void);

// After the FIELD_STREAM fields of a frame: switches the ADC to the rate the
// streams need.
void streams_update_rate(void);

#endif // FIELD_STREAM_H
