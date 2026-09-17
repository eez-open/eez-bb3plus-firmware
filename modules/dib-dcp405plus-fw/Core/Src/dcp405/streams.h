#ifndef STREAMS_H
#define STREAMS_H

////////////////////////////////////////////////////////////////////////////////
// Sample streams of the sampled module fields: U and I of the power channel
// (ch_u_mon, ch_i_mon), the shared module implementation in
// eez-bb3plus-module-interface/bb3-module.c, see bb3-module.h and "Field
// sample streams" in docs/module_protocol.md. BB3_MAX_STREAMS is in dcp405.h.
//
// Each raw ADC reading (hw_mon_readings_taken) is one sample, i24 (i16 above
// 85.3 kSPS, 15.6 effective bits at 128 kSPS). The ADC rate is
// CH_MON_READING_RATE_DEFAULT unless a stream needs a faster one
// (streams_update_rate).

#include "dcp405.h"

// All streams stopped (until BB3+ asks for them), at the current ADC rate
// (hw_mon_reading_rate). Called by protocol_init, with bb3_init.
void streams_init(void);

#endif // STREAMS_H
