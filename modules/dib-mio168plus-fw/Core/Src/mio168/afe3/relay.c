#include "afe3.h"

// Relay driver TLE75004 (SPIDER+, same SPI protocol as TLE75008 used in
// eez-bb3plus-sysmcu-firmware)
// SPI4
#define AFE3_RELAY_CS_CODE 0b000

// SPI mode 1, 16-bit frames (sent as two bytes, MSB first)
#define CLK_PHASE SPI_PHASE_2EDGE

// Frame: 2-bit command (10 - write, 01 - read), ADDR0 (4 bits), ADDR1 (2 bits),
// data (8 bits)
#define CMD_WRITE_OUT  0x80 // write(10) + ADDR0(0000) + ADDR1(00)
#define CMD_WRITE_HWCR 0x8C // write(10) + ADDR0(0011) + ADDR1(00)
#define CMD_READ_INST  0x46 // read(01) + ADDR0(0001) + ADDR1(10)
// second byte of the read INST command, same as in
// eez-bb3plus-sysmcu-firmware
#define CMD_READ_INST_DATA 0x02

// HWCR.RST: reset all registers to default (all outputs off), self clearing
#define HWCR_RST 0x40

// Register content response to the read INST command: 10 + echoed address
#define RESPONSE_INST 0x86

// OUT0_LS: ISEL5#2
// OUT1_LS: ISEL5#4
// OUT2_LS: ISEL#2
// OUT3_LS: ISEL#4
#define OUTPUTS_MASK 0x0F

static uint8_t relay_outputs;

static HAL_StatusTypeDef transfer(uint8_t cmd, uint8_t data, uint8_t *rx) {
    uint8_t tx[] = { cmd, data };
    return afe3_spi4_transfer(AFE3_RELAY_CS_CODE, CLK_PHASE, tx, rx, sizeof(tx));
}

bool afe3_relay_init(void) {
    // By default all zero (reset clears OUT register)
    relay_outputs = 0;
    if (transfer(CMD_WRITE_HWCR, HWCR_RST, NULL) != HAL_OK) {
        return false;
    }

    // Test communication: response to a read comes with the next frame, so
    // the read INST command is sent twice.
    uint8_t rx[2] = { 0 };
    if (transfer(CMD_READ_INST, CMD_READ_INST_DATA, NULL) != HAL_OK || transfer(CMD_READ_INST, CMD_READ_INST_DATA, rx) != HAL_OK) {
        return false;
    }
    return rx[0] == RESPONSE_INST;
}

bool afe3_relay_set_outputs(uint8_t outputs) {
    outputs &= OUTPUTS_MASK;
    if (transfer(CMD_WRITE_OUT, outputs, NULL) != HAL_OK) {
        return false;
    }
    relay_outputs = outputs;
    return true;
}

uint8_t afe3_relay_get_outputs(void) {
    return relay_outputs;
}
