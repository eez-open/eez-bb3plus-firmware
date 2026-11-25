#ifndef DCP405_H
#define DCP405_H

// The main header of the DCP405+ firmware, the part of the firmware and of the
// simulator (src/). The other files get the module runtime (bb3-module.h) and
// its options through this header. It has no HAL: what only the board has (the
// HAL handles, the drivers, the links with BB3+) is in hw/board.h, and the code
// in src/ reaches the hardware through the hw_... functions of channel.h,
// implemented in src/hw/ and in src/simulator/module.c.
//
// DCP405_SIMULATOR: built as a dynamic library for the BB3+ simulator
// (simulator/CMakeLists.txt): src/ without src/hw/.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// sampled fields u.mon and i.mon (streams.c)
#define DCP405_NUM_STREAMS 2
// DCP405+ has one module channel (the power channel)
#define DCP405_NUM_CHANNELS 1
#define CHANNEL_POWER 0

// module runtime and generated module fields
#include <bb3-module.h>
#include "module_fields.h"

////////////////////////////////////////////////////////////////////////////////
// The state shared by the files (defined in hw/dcp405.c and in
// src/simulator/module.c)

typedef struct {
    // the codes the DACs output (dac.c, the simulator)
    uint16_t u_dac;
    uint16_t i_dac;

    // measured ADC readings per second, for DIAG:INFO:ADC? (the runtime
    // measures the rate for BB3+ by itself)
    uint32_t measured_reading_rate;

    // CPU load in the last second (permille of the CPU cycles) and the ADC
    // capture counters, see update_measurements(), DIAG:INFO:CPU? and ADC? (not
    // measured in the simulator)
    struct {
        uint16_t adc_isr;
        uint16_t usb_isr;
        uint16_t usb_build;
        uint32_t loops_per_second;
        uint32_t usb_frames_per_second;
        uint32_t adc_busy;
        uint32_t adc_errors;
        uint32_t adc_stalls;
    } diag;
} dcp405_global_vars_t;

extern dcp405_global_vars_t global_vars;

////////////////////////////////////////////////////////////////////////////////
// protocol.c

// Comm protocol with BB3+ (bb3-module.h): the frames received over a link go
// to bb3_link_on_frame_received, the frames to send are built by bb3_link_build_frame.
// Call before the links are used. Returns false if the runtime refused its
// configuration (bb3_init).
bool protocol_init(void);

////////////////////////////////////////////////////////////////////////////////
// dac_output.c

// Period of dac_tick(), the ramps and waveforms are computed in these steps.
#define DAC_TICK_PERIOD_SEC (200.0e-6f)

// The DAC values the outputs should have in this tick, then the ramps and the
// waveforms advance by one tick. What the DACs output is set with the hw_...
// functions in channel.h.
void dac_compute_values(uint16_t *u_dac, uint16_t *i_dac);
// The DAC value of the resource (CH_RESOURCE_...) in this tick, nothing
// advances
uint16_t dac_get_value(uint8_t resource);

#endif // DCP405_H
