#include "afe3/afe3.h"

// Digital inputs, IO Expander PCAL9714 (same as AFE3 IOEXP, see afe3/ioexp.c)
// SPI4
#define DIN_IOEXP_CS_CODE 0b110

// SPI mode 0
#define CLK_PHASE SPI_PHASE_1EDGE

// SPI slave address byte 0100 000 R/W (ADDR pin connected to VSS)
#define ADDRESS 0x40
#define READ 0x01
#define WRITE 0x00

#define REG_INPUT_PORT_0 0x00
#define REG_CONF_PORT_0  0x06

// Inputs: P0_0 .. P0_7 - DIN1 .. DIN8
#define INPUTS_MASK 0xFF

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

    // verify that the IOEXP is there
    uint8_t value;
    bool result = read_reg(REG_CONF_PORT_0, &value);
    return result && value == INPUTS_MASK;
}

bool read_din(uint8_t *state) {
    return read_reg(REG_INPUT_PORT_0, state);
}
