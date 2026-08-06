#include "afe3/afe3.h"

// IO Expander PCAL9714 IOEXP1 (same as AFE3 IOEXP, see afe3/ioexp.c)
// SPI4
#define DIN_IOEXP_CS_CODE 0b110

// SPI mode 0
#define CLK_PHASE SPI_PHASE_1EDGE

// SPI slave address byte 0100 000 R/W (ADDR pin connected to VSS)
#define ADDRESS 0x40
#define READ 0x01
#define WRITE 0x00

#define REG_INPUT_PORT_0  0x00
#define REG_INPUT_PORT_1  0x01
#define REG_OUTPUT_PORT_1 0x03
#define REG_CONF_PORT_0   0x06
#define REG_CONF_PORT_1   0x07

// Port 0 inputs: P0_0 .. P0_7 - DIN1 .. DIN8
#define INPUTS_MASK 0xFF

// Port 1: P1_0 SLOW_DIN, P1_1 LEVEL_DIN, P1_2 BIAS_EN outputs, the rest
// (P1_3 AFE_ID0, P1_4 AFE_ID1, P1_5 DAC_ALARM) inputs
#define PORT_1_CONF ((uint8_t)~IOEXP1_OUTPUTS_MASK)

static uint8_t port1_outputs;

static bool write_reg(uint8_t reg, uint8_t value) {
    uint8_t tx[] = { ADDRESS | WRITE, reg, value };
    return afe3_spi4_transfer(DIN_IOEXP_CS_CODE, CLK_PHASE, tx, NULL, sizeof(tx)) == HAL_OK;
}

static bool read_reg(uint8_t reg, uint8_t *value) {
    uint8_t tx[] = { ADDRESS | READ, reg, 0 };
    uint8_t rx[sizeof(tx)];
    if (afe3_spi4_transfer(DIN_IOEXP_CS_CODE, CLK_PHASE, tx, rx, sizeof(tx)) != HAL_OK) {
        return false;
    }
    *value = rx[2];
    return true;
}

bool din_ioexp_init(void) {
    // all port 0 pins inputs (power-up default, set again in case the IOEXP
    // wasn't reset)
    if (!write_reg(REG_CONF_PORT_0, INPUTS_MASK)) {
        return false;
    }

    // port 1 outputs register is all ones after power-up, so it is set
    // before the pins are switched from inputs to outputs
    if (!write_reg(REG_OUTPUT_PORT_1, port1_outputs) || !write_reg(REG_CONF_PORT_1, PORT_1_CONF)) {
        return false;
    }

    // verify that the IOEXP is there
    uint8_t value;
    bool result = read_reg(REG_CONF_PORT_0, &value);
    return result && value == INPUTS_MASK;
}

bool read_din(uint8_t *state) {
    if (adc_is_din_paused()) {
        // SPI4 would take the time of an ADC reading
        *state = readings_get_din();
        return true;
    }
    return read_reg(REG_INPUT_PORT_0, state);
}

bool read_din_unlocked(uint8_t *state) {
    uint8_t tx[] = { ADDRESS | READ, REG_INPUT_PORT_0, 0 };
    uint8_t rx[sizeof(tx)];
    if (afe3_spi4_transfer_unlocked(DIN_IOEXP_CS_CODE, CLK_PHASE, tx, rx, sizeof(tx)) != HAL_OK) {
        return false;
    }
    *state = rx[2];
    return true;
}

bool ioexp1_set_outputs(uint8_t outputs) {
    outputs &= IOEXP1_OUTPUTS_MASK;
    if (!write_reg(REG_OUTPUT_PORT_1, outputs)) {
        return false;
    }
    port1_outputs = outputs;
    return true;
}

uint8_t ioexp1_get_outputs(void) {
    return port1_outputs;
}

bool ioexp1_read_inputs(uint8_t *inputs) {
    return read_reg(REG_INPUT_PORT_1, inputs);
}
