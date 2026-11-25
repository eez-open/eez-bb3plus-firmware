#include "hw/board.h"
#include "afe3/afe3.h"

////////////////////////////////////////////////////////////////////////////////
// AFE3 IO expander PCAL9714 (pcal9714.c)

#define AFE3_IOEXP_CS_CODE 0b111

// Outputs:
//   P0_0: USEL1#3
//   P0_1: USEL20#3
//   P0_2: USEL100#3
//   P0_3: USEL#1
//   P0_4: ISEL_LOW#4
//   P0_5: ISEL_MID#4
#define OUTPUTS_MASK 0x3F

static uint8_t ioexp_outputs;

static bool write_reg(uint8_t reg, uint8_t value) {
    return pcal9714_write_reg(AFE3_IOEXP_CS_CODE, reg, value);
}

static bool read_reg(uint8_t reg, uint8_t *value) {
    return pcal9714_read_reg(AFE3_IOEXP_CS_CODE, reg, value);
}

bool afe3_ioexp_init(void) {
    // By default all outputs should be zero. Outputs register is all ones
    // after power-up, so it is cleared before the pins are switched from
    // inputs (power-up default) to outputs.
    ioexp_outputs = 0;
    if (!write_reg(PCAL9714_REG_OUTPUT_PORT_0, 0)) {
        return false;
    }

    // P0_0 .. P0_5 outputs, P0_6, P0_7 and port 1 stay inputs
    uint8_t conf = (uint8_t)~OUTPUTS_MASK;
    if (!write_reg(PCAL9714_REG_CONF_PORT_0, conf)) {
        return false;
    }

    // verify that the IOEXP is there
    uint8_t value;
    return read_reg(PCAL9714_REG_CONF_PORT_0, &value) && value == conf;
}

bool afe3_ioexp_set_outputs(uint8_t outputs) {
    outputs &= OUTPUTS_MASK;
    if (!write_reg(PCAL9714_REG_OUTPUT_PORT_0, outputs)) {
        return false;
    }
    ioexp_outputs = outputs;
    return true;
}

uint8_t afe3_ioexp_get_outputs(void) {
    return ioexp_outputs;
}

bool afe3_ioexp_read_diag(uint8_t *diag) {
    uint8_t value;
    if (!read_reg(PCAL9714_REG_INPUT_PORT_1, &value)) {
        return false;
    }
    *diag = value & (AFE3_IOEXP_DIAG_1 | AFE3_IOEXP_DIAG_2);
    return true;
}
