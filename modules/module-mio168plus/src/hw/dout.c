#include "mio168.h"

////////////////////////////////////////////////////////////////////////////////
// Digital outputs DOUT1 .. DOUT8: OUT0 .. OUT7 of the high-side switch
// TLE75008 (tle7500x.c)

#define DOUT_CS_CODE 0b101

static uint8_t dout_state;

bool dout_hw_init(void) {
    // the reset clears the OUT register
    dout_state = 0;
    return tle7500x_init(DOUT_CS_CODE);
}

bool dout_hw_write(uint8_t state) {
    if (!tle7500x_write_outputs(DOUT_CS_CODE, state)) {
        return false;
    }
    dout_state = state;
    return true;
}

uint8_t dout_hw_get(void) {
    return dout_state;
}
