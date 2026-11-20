#include "mio168.h"

////////////////////////////////////////////////////////////////////////////////
// IO expander PCAL9714 on SPI4, SPI mode 0: the DIN IOEXP (din.c) and the AFE3
// IOEXP (afe3/ioexp.c). The SPI slave address byte is 0100 000 R/W, the ADDR
// pin is connected to VSS.

#define ADDRESS 0x40
#define READ 0x01
#define WRITE 0x00

#define CLK_PHASE SPI_PHASE_1EDGE

bool pcal9714_write_reg(uint8_t cs_code, uint8_t reg, uint8_t value) {
    uint8_t tx[] = { ADDRESS | WRITE, reg, value };
    return spi4_transfer(cs_code, CLK_PHASE, tx, NULL, sizeof(tx)) == HAL_OK;
}

bool pcal9714_read_reg(uint8_t cs_code, uint8_t reg, uint8_t *value) {
    uint8_t tx[] = { ADDRESS | READ, reg, 0 };
    uint8_t rx[sizeof(tx)];
    if (spi4_transfer(cs_code, CLK_PHASE, tx, rx, sizeof(tx)) != HAL_OK) {
        return false;
    }
    *value = rx[2];
    return true;
}

bool pcal9714_read_reg_unlocked(uint8_t cs_code, uint8_t reg, uint8_t *value) {
    uint8_t tx[] = { ADDRESS | READ, reg, 0 };
    uint8_t rx[sizeof(tx)];
    if (spi4_transfer_unlocked(cs_code, CLK_PHASE, tx, rx, sizeof(tx)) != HAL_OK) {
        return false;
    }
    *value = rx[2];
    return true;
}
