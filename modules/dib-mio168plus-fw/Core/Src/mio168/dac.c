#include "afe3/afe3.h"

////////////////////////////////////////////////////////////////////////////////
// DAC7760 (AOUT1, AOUT2) on SPI4, SPI mode 0. 24-bit frames: address byte and
// 16-bit data, MSB first. DAC7760 has no chip select, its LATCH is connected
// to the decoder output: it shifts in all the SPI4 traffic and latches the
// last 24 bits on the rising edge of LATCH, i.e. when the DAC is deselected
// after our frame.

static const uint8_t DAC7760_CS_CODE[2] = { 0b010, 0b011 };

// 90 MHz / 8 = 11.25 MHz (DAC7760 up to 30 MHz, DAC7563 up to 50 MHz), the
// function generator writes the DACs from the sample interrupt
#define DAC_SPI_PRESCALER SPI_BAUDRATEPRESCALER_8

#define DAC7760_CLK_PHASE SPI_PHASE_1EDGE

bool dac7760_write(uint8_t dac, uint8_t reg, uint16_t value) {
    if (dac >= 2) {
        return false;
    }
    uint8_t tx[] = { reg, (uint8_t)(value >> 8), (uint8_t)value };
    return afe3_spi4_transfer_ex(DAC7760_CS_CODE[dac], DAC7760_CLK_PHASE, DAC_SPI_PRESCALER, tx, NULL, sizeof(tx)) == HAL_OK;
}

////////////////////////////////////////////////////////////////////////////////
// DAC7563 (AOUT3, AOUT4) on SPI4, SPI mode 1 (data is latched on the falling
// edge of SCLK). 24-bit frames started by SYNC low: command (C2..C0) and
// address (A2..A0) byte and 16-bit data, the 12-bit code is left aligned.

#define DAC7563_CS_CODE 0b100

#define DAC7563_CLK_PHASE SPI_PHASE_2EDGE

// write to input register n and update DAC register n
#define DAC7563_CMD_WRITE_UPDATE 0b00011000
// gain register (both channels gain 1)
#define DAC7563_CMD_GAIN 0b00000010
#define DAC7563_GAIN_1 0x0003
// internal reference on
#define DAC7563_CMD_REFERENCE 0b00111000
#define DAC7563_REFERENCE_ON 0x0001

static bool dac7563_command(uint8_t cmd, uint16_t data) {
    uint8_t tx[] = { cmd, (uint8_t)(data >> 8), (uint8_t)data };
    return afe3_spi4_transfer_ex(DAC7563_CS_CODE, DAC7563_CLK_PHASE, DAC_SPI_PRESCALER, tx, NULL, sizeof(tx)) == HAL_OK;
}

bool dac7563_init(void) {
    // internal reference, gain 1: 0 .. 2.5 V
    return dac7563_command(DAC7563_CMD_REFERENCE, DAC7563_REFERENCE_ON) &&
        dac7563_command(DAC7563_CMD_GAIN, DAC7563_GAIN_1);
}

bool dac7563_write(uint8_t channel, uint16_t code) {
    if (channel >= 2) {
        return false;
    }
    if (code > 4095) {
        code = 4095;
    }
    return dac7563_command(DAC7563_CMD_WRITE_UPDATE | channel, (uint16_t)(code << 4));
}
