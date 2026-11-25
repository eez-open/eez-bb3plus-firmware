#include "hw/board.h"
#include "afe3/afe3.h"

////////////////////////////////////////////////////////////////////////////////
// AFE3 relay driver TLE75004 (tle7500x.c)

#define AFE3_RELAY_CS_CODE 0b000

// OUT0_LS: ISEL5#2
// OUT1_LS: ISEL5#4
// OUT2_LS: ISEL#2
// OUT3_LS: ISEL#4
#define OUTPUTS_MASK 0x0F

static uint8_t relay_outputs;

bool afe3_relay_init(void) {
    // the reset clears the OUT register
    relay_outputs = 0;
    return tle7500x_init(AFE3_RELAY_CS_CODE);
}

bool afe3_relay_set_outputs(uint8_t outputs) {
    outputs &= OUTPUTS_MASK;
    if (!tle7500x_write_outputs(AFE3_RELAY_CS_CODE, outputs)) {
        return false;
    }
    relay_outputs = outputs;
    return true;
}

uint8_t afe3_relay_get_outputs(void) {
    return relay_outputs;
}
